// pcprof: which guest code the JIT time goes to. A sampling profiler for the host app, off until asked.
//
// Touch <HOME>/Documents/pcprof (its contents: seconds to sample, default 10) and a thread samples, about once a
// millisecond, the host PC of every guest thread (host threads named "<pid>.<exe>.<tid>"). Samples inside JIT code
// are mapped back to their translated block (dynarmic_jit_resolve_pcs) and written to <HOME>/Documents/pcprof.txt:
// per thread, then the guest PCs with the most samples (block entry PC + host offset into the block, shared-cache
// space or the task's own). Samples outside JIT code are counted per host image (GL driver, our kernel, libsystem).
// The trigger file is removed when sampling starts. thread_get_state stops the sampled thread for a moment: the
// sampled app runs a little slower while it is on.
#include <dlfcn.h>
#include <mach/mach.h>
#include <pthread.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" void dynarmic_jit_resolve_pcs(const uintptr_t* pcs, size_t n, unsigned long long* desc_out, unsigned* off_out,
                                         unsigned char* shared_out);
extern "C" bool purplish_jit_pool_range(uintptr_t* rx, size_t* size);   // dual_map.cpp
extern "C" void dynarmic_a32_state_peek(const void* state, unsigned* pc, unsigned* lr, unsigned* upper);
extern "C" unsigned long long dynarmic_jit_far_links();
extern "C" bool ios_user_guest_image(int pid, uint32_t pc, char* name, size_t n, uint32_t* base);   // main.cpp

namespace {

struct ThreadInfo { thread_act_t port; std::string name; };
struct Peek { uintptr_t host; unsigned gpc, lr, upper; };

std::vector<ThreadInfo> guest_threads() {
    std::vector<ThreadInfo> out;
    thread_act_array_t th = nullptr;
    mach_msg_type_number_t n = 0;
    if (task_threads(mach_task_self(), &th, &n) != KERN_SUCCESS) return out;
    const thread_act_t self = mach_thread_self();
    for (mach_msg_type_number_t i = 0; i < n; i++) {
        char nm[64] = {};
        if (pthread_t p = pthread_from_mach_thread_np(th[i])) pthread_getname_np(p, nm, sizeof nm);
        // Guest threads: "<pid>.<exe>.<tid>" (cpu/ thread naming)
        if (th[i] != self && nm[0] >= '0' && nm[0] <= '9' && strchr(nm, '.')) out.push_back({th[i], nm});
        else mach_port_deallocate(mach_task_self(), th[i]);
    }
    mach_port_deallocate(mach_task_self(), self);
    vm_deallocate(mach_task_self(), (vm_address_t)th, n * sizeof(thread_act_t));
    return out;
}

uintptr_t thread_pc(thread_act_t t, uintptr_t* x28 = nullptr) {
#if defined(__arm64__) || defined(__aarch64__)
    arm_thread_state64_t s;
    mach_msg_type_number_t c = ARM_THREAD_STATE64_COUNT;
    if (thread_get_state(t, ARM_THREAD_STATE64, (thread_state_t)&s, &c) != KERN_SUCCESS) return 0;
    if (x28) *x28 = (uintptr_t)s.__x[28];
    return (uintptr_t)arm_thread_state64_get_pc(s);
#else
    (void)t;
    return 0;
#endif
}

std::string image_of(uintptr_t pc) {
    Dl_info d{};
    if (pc && dladdr((void*)pc, &d) && d.dli_fname) {
        const char* b = strrchr(d.dli_fname, '/');
        std::string r = b ? b + 1 : d.dli_fname;
        if (d.dli_sname) r += std::string(" ") + d.dli_sname;
        return r;
    }
    return "?";
}

std::string wait_stack(thread_act_t t, std::unordered_map<uintptr_t, std::string>& cache) {
#if defined(__arm64__) || defined(__aarch64__)
    arm_thread_state64_t s;
    mach_msg_type_number_t c = ARM_THREAD_STATE64_COUNT;
    if (thread_get_state(t, ARM_THREAD_STATE64, (thread_state_t)&s, &c) != KERN_SUCCESS) return "?";
    std::vector<uintptr_t> pcs{(uintptr_t)arm_thread_state64_get_pc(s), (uintptr_t)arm_thread_state64_get_lr(s)};
    uintptr_t fp = (uintptr_t)arm_thread_state64_get_fp(s);
    for (int i = 0; i < 24 && fp && !(fp & 7); i++) {
        uintptr_t fr[2] = {};
        vm_size_t got = 0;
        if (vm_read_overwrite(mach_task_self(), (vm_address_t)fp, sizeof fr, (vm_address_t)fr, &got) != KERN_SUCCESS) break;
        if (!fr[1]) break;
        pcs.push_back(fr[1] & 0x0000000fffffffffull);
        if (fr[0] <= fp) break;
        fp = fr[0];
    }
    std::string out;
    int n = 0;
    for (uintptr_t pc : pcs) {
        auto it = cache.find(pc);
        if (it == cache.end()) it = cache.emplace(pc, image_of(pc)).first;
        std::string nm = it->second;
        // System frames after the first: skip (the wait primitive is enough), keep our own frames
        if (n > 0 && (nm.rfind("libsystem_", 0) == 0 || nm.rfind("libc++", 0) == 0 || nm.rfind("libdispatch", 0) == 0)) continue;
        if (nm.size() > 90) nm.resize(90);
        if (!out.empty()) out += " < ";
        out += nm;
        if (++n >= 8) break;
    }
    return out;
#else
    (void)t; (void)cache;
    return "?";
#endif
}

void run(const std::string& out_path, int secs) {
    uintptr_t rx = 0;
    size_t size = 0;
    purplish_jit_pool_range(&rx, &size);
    std::unordered_map<std::string, std::unordered_map<uintptr_t, unsigned>> jit;   // thread -> host pc -> samples
    std::unordered_map<std::string, std::unordered_map<std::string, unsigned>> other; // thread -> image -> samples
    std::unordered_map<std::string, unsigned> total;
    std::unordered_map<std::string, std::vector<Peek>> peeks;
    std::unordered_map<std::string, std::unordered_map<std::string, unsigned>> waits;   // thread -> stack -> samples
    std::unordered_map<uintptr_t, std::string> img_cache;
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(secs);
    auto refresh = std::chrono::steady_clock::now();
    std::vector<ThreadInfo> ths = guest_threads();
    unsigned ticks = 0;
    while (std::chrono::steady_clock::now() < end) {
        if (std::chrono::steady_clock::now() > refresh + std::chrono::milliseconds(500)) {
            for (auto& t : ths) mach_port_deallocate(mach_task_self(), t.port);
            ths = guest_threads();
            refresh = std::chrono::steady_clock::now();
        }
        for (auto& t : ths) {
            // Only threads that are running now (a blocked thread's PC is its syscall: not CPU time).
            thread_basic_info_data_t bi;
            mach_msg_type_number_t c = THREAD_BASIC_INFO_COUNT;
            if (thread_info(t.port, THREAD_BASIC_INFO, (thread_info_t)&bi, &c) != KERN_SUCCESS) continue;
            if (bi.run_state != TH_STATE_RUNNING) {
                // Blocked: where (host stack, frame-pointer walk; reads go through vm_read_overwrite so a stale
                // frame cannot fault). Grouped by the first frames inside Purplish.
                waits[t.name][wait_stack(t.port, img_cache)]++;
                continue;
            }
            uintptr_t x28 = 0;
            const uintptr_t pc = thread_pc(t.port, &x28);
            if (!pc) continue;
            total[t.name]++;
            if (pc >= rx && pc < rx + size) {
                jit[t.name][pc]++;
                // Guest state (X28 in JIT code): where a dispatcher sample is headed (regs[15]) and LR
                if (x28 > 0x100000000ull && !(x28 & 7)) {
                    Peek p{pc, 0, 0, 0};
                    dynarmic_a32_state_peek((const void*)x28, &p.gpc, &p.lr, &p.upper);
                    peeks[t.name].push_back(p);
                }
            }
            else {
                auto it = img_cache.find(pc);
                if (it == img_cache.end()) it = img_cache.emplace(pc, image_of(pc)).first;
                other[t.name][it->second]++;
            }
        }
        ticks++;
        std::this_thread::sleep_for(std::chrono::microseconds(1000));
    }
    for (auto& t : ths) mach_port_deallocate(mach_task_self(), t.port);

    FILE* f = fopen(out_path.c_str(), "w");
    if (!f) return;
    fprintf(f, "pcprof: %d s, %u ticks, JIT pool %#lx +%#zx, far links so far %llu\n", secs, ticks, (unsigned long)rx, size,
            dynarmic_jit_far_links());
    std::vector<std::pair<unsigned, std::string>> byth;
    for (auto& [n, c] : total) byth.push_back({c, n});
    std::sort(byth.rbegin(), byth.rend());
    for (auto& [c, name] : byth) {
        unsigned js = 0;
        for (auto& [pc, k] : jit[name]) js += k;
        fprintf(f, "\n== %s: %u running samples, %u in JIT code (%.0f%%)\n", name.c_str(), c, js, c ? 100.0 * js / c : 0.0);
        std::vector<std::pair<unsigned, std::string>> oi;
        for (auto& [img, k] : other[name]) oi.push_back({k, img});
        std::sort(oi.rbegin(), oi.rend());
        for (size_t i = 0; i < oi.size() && i < 15; i++) fprintf(f, "   host %5u %5.1f%%  %s\n", oi[i].first, 100.0 * oi[i].first / c, oi[i].second.c_str());
        if (!js) continue;
        std::vector<uintptr_t> pcs;
        std::vector<unsigned> cnt;
        for (auto& [pc, k] : jit[name]) { pcs.push_back(pc); cnt.push_back(k); }
        std::vector<unsigned long long> desc(pcs.size());
        std::vector<unsigned> off(pcs.size());
        std::vector<unsigned char> sh(pcs.size());
        dynarmic_jit_resolve_pcs(pcs.data(), pcs.size(), desc.data(), off.data(), sh.data());
        std::map<std::pair<unsigned long long, unsigned char>, unsigned> byblock;   // block -> samples
        std::map<std::pair<unsigned long long, unsigned char>, unsigned> maxoff;   // block -> largest host offset sampled
        for (size_t i = 0; i < pcs.size(); i++) {
            byblock[{desc[i], sh[i]}] += cnt[i];
            unsigned& m = maxoff[{desc[i], sh[i]}];
            m = std::max(m, off[i]);
        }
        std::vector<std::pair<unsigned, std::pair<unsigned long long, unsigned char>>> bb;
        for (auto& [k, v] : byblock) bb.push_back({v, k});
        std::sort(bb.rbegin(), bb.rend());
        fprintf(f, "   guest blocks: %zu (top 60; pc = block entry, T = Thumb)\n", bb.size());
        for (size_t i = 0; i < bb.size() && i < 60; i++) {
            const unsigned long long d = bb[i].second.first;
            if (d >> 63) {
                static const char* const kHelper[] = {"run_code", "step_code", "return_to_dispatcher", "return_from_run_code",
                    "read_memory_8", "read_memory_16", "read_memory_32", "read_memory_64", "read_memory_128",
                    "wrapped_read_memory_8", "wrapped_read_memory_16", "wrapped_read_memory_32", "wrapped_read_memory_64", "wrapped_read_memory_128",
                    "exclusive_read_memory_8", "exclusive_read_memory_16", "exclusive_read_memory_32", "exclusive_read_memory_64", "exclusive_read_memory_128",
                    "write_memory_8", "write_memory_16", "write_memory_32", "write_memory_64", "write_memory_128",
                    "wrapped_write_memory_8", "wrapped_write_memory_16", "wrapped_write_memory_32", "wrapped_write_memory_64", "wrapped_write_memory_128",
                    "exclusive_write_memory_8", "exclusive_write_memory_16", "exclusive_write_memory_32", "exclusive_write_memory_64", "exclusive_write_memory_128",
                    "call_svc", "exception_raised", "dc_raised", "ic_raised", "isb_raised", "get_cntpct", "add_ticks", "get_ticks_remaining", "page_table_slow_path", "return_to_dispatcher_set_pc", "fast_dispatch_fill", "exclusive_slow_path"};
                const unsigned hi = (unsigned)(d & 0xffff);
                fprintf(f, "   jit   %5u %5.1f%%  dynarmic helper %s (%s space)\n", bb[i].first, 100.0 * bb[i].first / c,
                        hi < sizeof kHelper / sizeof *kHelper ? kHelper[hi] : "?", bb[i].second.second ? "shared" : "task");
                continue;
            }
            char img[96] = "?";
            uint32_t base = 0;
            const uint32_t gpc = (uint32_t)(d & 0xffffffffull);
            const bool known = ios_user_guest_image(atoi(name.c_str()), gpc, img, sizeof img, &base);
            fprintf(f, "   guest %5u %5.1f%%  pc %08x%s %-7s %s+%#x  (host +%#x max)\n", bb[i].first, 100.0 * bb[i].first / c, gpc,
                    (d >> 32) & 1 ? "T" : " ", bb[i].second.second ? "shared" : "task", img, known ? gpc - base : 0, maxoff[bb[i].second]);
        }
        {
            unsigned nw = 0;
            std::vector<std::pair<unsigned, std::string>> wv;
            for (auto& [k, v] : waits[name]) { wv.push_back({v, k}); nw += v; }
            std::sort(wv.rbegin(), wv.rend());
            fprintf(f, "   blocked samples: %u (top 12 host stacks)\n", nw);
            for (size_t i = 0; i < wv.size() && i < 12; i++) fprintf(f, "   wait  %5u  %s\n", wv[i].first, wv[i].second.c_str());
        }
        // Dispatcher samples: the guest PC each was headed to (regs[15] is stored before the jump to the dispatcher),
        // with its most common LR. Tells a missed direct link / RSB miss / plain indirect branch apart.
        std::vector<Peek>& pk = peeks[name];
        if (pk.empty()) continue;
        std::vector<uintptr_t> hp;
        for (auto& p : pk) hp.push_back(p.host);
        std::vector<unsigned long long> pd(hp.size());
        std::vector<unsigned> po(hp.size());
        std::vector<unsigned char> ps(hp.size());
        dynarmic_jit_resolve_pcs(hp.data(), hp.size(), pd.data(), po.data(), ps.data());
        std::map<unsigned long long, std::pair<unsigned, std::map<unsigned, unsigned>>> tgt;   // target -> samples, lr -> n
        unsigned nd = 0;
        for (size_t i = 0; i < pk.size(); i++) {
            if (pd[i] != ((1ull << 63) | 2)) continue;   // return_to_dispatcher
            nd++;
            auto& e = tgt[pk[i].gpc | (unsigned long long)(pk[i].upper & 1) << 32];
            e.first++;
            e.second[pk[i].lr]++;
        }
        std::vector<std::pair<unsigned, unsigned long long>> tv;
        for (auto& [k, v] : tgt) tv.push_back({v.first, k});
        std::sort(tv.rbegin(), tv.rend());
        fprintf(f, "   dispatcher targets: %u samples, %zu distinct (top 40; T = Thumb; lr = most common LR)\n", nd, tv.size());
        for (size_t i = 0; i < tv.size() && i < 40; i++) {
            const unsigned g = (unsigned)tv[i].second;
            unsigned lr = 0, lrn = 0;
            for (auto& [l, n] : tgt[tv[i].second].second) if (n > lrn) { lr = l; lrn = n; }
            char img[96] = "?", limg[96] = "?";
            uint32_t base = 0, lbase = 0;
            const bool k1 = ios_user_guest_image(atoi(name.c_str()), g, img, sizeof img, &base);
            const bool k2 = ios_user_guest_image(atoi(name.c_str()), lr & ~1u, limg, sizeof limg, &lbase);
            fprintf(f, "   disp  %5u %5.1f%%  -> %08x%s %s+%#x   lr %08x %s+%#x (%u/%u)\n", tv[i].first, 100.0 * tv[i].first / c, g,
                    (tv[i].second >> 32) & 1 ? "T" : " ", img, k1 ? g - base : 0, lr, limg, k2 ? (lr & ~1u) - lbase : 0, lrn, tv[i].first);
        }
    }
    fclose(f);
    fprintf(stderr, "[pcprof] wrote %s (%u ticks)\n", out_path.c_str(), ticks);
}

}  // namespace

// Started once the JIT pool is up (dual_map.cpp): polls for the trigger file every second.
void pcprof_start() {
    const char* h = getenv("HOME");
    if (!h) return;
    const std::string trig = std::string(h) + "/Documents/pcprof", out = std::string(h) + "/Documents/pcprof.txt";
    std::thread([trig, out] {
        pthread_setname_np("pcprof");
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            FILE* f = fopen(trig.c_str(), "r");
            if (!f) continue;
            int secs = 0;
            if (fscanf(f, "%d", &secs) != 1 || secs <= 0 || secs > 120) secs = 10;
            fclose(f);
            unlink(trig.c_str());
            fprintf(stderr, "[pcprof] sampling %d s\n", secs);
            run(out, secs);
        }
    }).detach();
}
