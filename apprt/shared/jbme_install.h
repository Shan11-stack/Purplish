// JailbreakMe (3.0 on iOS 4.x, 2.0 on iOS 3.1.x), the host half (the guest half is apprt/ios/guest/jbme.c). Safari met the site's payload
// PDF and opened /dev/purplish/jbme (native/kern/bsd_file.cpp -> ios_user_guest_event "jbme"): the host stands in for
// what the 2011 exploit left behind and installs Legacy-iOS-Kit's Cydia bootstrap (freeze, as Settings > Jailbreak) into
// the live overlay, in the background. Progress goes to the guest's /var/mobile/Media/Purplish/jbme-progress,
// "<permille> <state>\n" (state: loading | installing | done | failed); SpringBoard's half of jbme.c shows it as a
// downloading Cydia icon. Then a marker for appinstalld, which runs Cydia's boot job as root (uicache: the Home icon)
// and writes "installing" / "done".
// iOS 3 (2.0, progress shown in Safari's own alerts): Safari leaves inbox/jbme-hold while its "Downloading..." bar
// fills, so the unpack waits for it, and inbox/jbme-cancel (its Cancel) stops the install before the unpack.
#pragma once
#include "ipsw.h"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>

namespace jbme {

inline void put_progress(const std::string& ov, int permille, const char* state) {
    std::string dir = ov + "/private/var/mobile/Media/Purplish";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string tmp = dir + "/.jbme-progress", dst = dir + "/jbme-progress";
    if (FILE* f = fopen(tmp.c_str(), "w")) {
        fprintf(f, "%d %s\n", permille, state);
        fclose(f);
        rename(tmp.c_str(), dst.c_str());
    }
}

// Starts the install; false if one is already running. mu: the app's erase lock (no erase while unpacking).
inline bool start(const std::string& ov, const std::string& rootfs, const std::string& tarball, const std::string& src,
                  std::mutex& mu, std::function<void(const std::string&)> log) {
    static std::atomic<bool> busy{false};
    if (ov.empty() || busy.exchange(true)) return false;
    put_progress(ov, 0, "loading");
    std::thread([=, &mu] {
        std::string err;
        bool ok = true;
        const std::string inbox = ov + "/private/var/mobile/Media/Purplish/inbox";
        auto cancelled = [&] { return access((inbox + "/jbme-cancel").c_str(), F_OK) == 0; };
        {
            std::lock_guard<std::mutex> lk(mu);
            if (!ipsw::overlay_jailbroken(ov)) {
                int last = -1;
                auto step = [&](int p) { if (p / 20 != last / 20) { put_progress(ov, p, "loading"); last = p; } };
                ok = ipsw::fetch_bootstrap(ipsw::cydia_bootstrap_ios6(), src, tarball,
                                           [&](uint64_t d, uint64_t n) { step(n ? (int)(300 * d / n) : 0); return !cancelled(); }, &err);
                if (ok) put_progress(ov, 300, "loading");   // downloaded (or cached: no progress calls)
                for (int k = 0; ok && k < 240 && access((inbox + "/jbme-hold").c_str(), F_OK) == 0 && !cancelled(); k++)
                    usleep(250000);
                if (ok && cancelled()) { ok = false; err = "cancelled"; }
                if (ok) {
                    ipsw::JailbreakOptions o;
                    o.tarball = tarball; o.rootfs = rootfs; o.overlay = ov;
                    o.progress = [&](uint64_t d, uint64_t n) { step(300 + (n ? (int)(550 * d / n) : 0)); };
                    auto r = ipsw::install_bootstrap(o);
                    ok = r.ok;
                    if (!ok) err = r.error;
                    else log("JailbreakMe: Cydia unpacked, " + std::to_string(r.files) + " files");
                }
            }
        }
        if (!ok) {
            log("JailbreakMe: " + err);
            put_progress(ov, 0, "failed");
        } else {
            put_progress(ov, 850, "loading");
            std::error_code ec;
            std::filesystem::create_directories(inbox, ec);
            if (FILE* f = fopen((inbox + "/jbme-post").c_str(), "w")) fclose(f);
        }
        busy = false;
    }).detach();
    return true;
}

} // namespace jbme
