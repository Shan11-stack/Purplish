// jbme.dylib: JailbreakMe 3.0 on iOS 4 (Safari). Inserted into MobileSafari only (IOSUSER_EXEC_ENV, set by the host
// next to the TLS shim). Not an exploit and it contains none: the page's Install button points a hidden iframe at the
// site's own PDF (a data: URL), which MobileSafari hands to WebKit's WebPDFView. This replaces
// -[WebPDFView finishedLoadingWithDataSource:]: when the finished data is one of the site's known payload PDFs
// (SHA-256), the bytes are never given to CoreGraphics (nothing of the PDF is parsed or run) and the emulator is
// asked, through the guest->host event file /dev/purplish/jbme, to do what the exploit's install stage did: unpack the
// Cydia bootstrap (native/ipsw/jailbreak.cpp, jbme_install). The open() returns once the host has finished, so Safari
// stands still for the install as it did on a real phone: the page's 50 ms timer sees a gap of seconds and shows its
// "success" page. Any other PDF goes to WebKit unchanged.
typedef unsigned int uint32_t;
typedef unsigned char uint8_t;
typedef unsigned long size_t;
typedef signed char BOOL;
typedef struct objc_class* Class;
typedef struct objc_object* id;
typedef struct objc_selector* SEL;
typedef struct objc_method* Method;
typedef void (*IMP)(void);

Class objc_getClass(const char*);
SEL sel_registerName(const char*);
Method class_getInstanceMethod(Class, SEL);
IMP method_setImplementation(Method, IMP);
id objc_msgSend(id, SEL, ...);
const uint8_t* CFDataGetBytePtr(const void*);
long CFDataGetLength(const void*);
int open(const char*, int, ...);
int close(int);
int write(int, const void*, unsigned long);
unsigned long strlen(const char*);
int snprintf(char*, size_t, const char*, ...);
int usleep(unsigned);

static void say(const char* s) { write(2, s, strlen(s)); }

// ---- SHA-256 (FIPS 180-4) ----
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t* h, const uint8_t* p) {
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static void sha256(const uint8_t* p, size_t n, char hex[65]) {
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    size_t i = 0;
    for (; i + 64 <= n; i += 64) sha256_block(h, p + i);
    uint8_t t[128];
    size_t r = n - i, k;
    for (k = 0; k < r; k++) t[k] = p[i + k];
    t[r] = 0x80;
    size_t tl = r < 56 ? 64 : 128;
    for (k = r + 1; k < tl; k++) t[k] = 0;
    unsigned long long bits = (unsigned long long)n * 8;
    for (k = 0; k < 8; k++) t[tl - 1 - k] = (uint8_t)(bits >> (8 * k));
    for (k = 0; k < tl; k += 64) sha256_block(h, t + k);
    static const char d[] = "0123456789abcdef";
    for (k = 0; k < 32; k++) { uint8_t b = (uint8_t)(h[k / 4] >> (24 - 8 * (k % 4))); hex[2 * k] = d[b >> 4]; hex[2 * k + 1] = d[b & 15]; }
    hex[64] = 0;
}

// The PDFs jailbreakme.com serves (Install sets them as data: URLs; the server picks by device and firmware build; they
// differ in the kernel offsets only). Hashes of the decoded bytes, taken from the site: iPhone 4.3 (8F190), 4.3.1
// (8G4), 4.3.3 (8J2), iPod touch 4.3.3, iPad 4.3.3. Others are not recognised and are shown like any PDF.
static const char* const kPayloads[] = {
    "394da4ca358f548e6641d6a04c468bd5515a45de45a6de40dab8fd8c765f702c",   // iPhone, 4.3.3 (8J2)
    "9daf068190c7c09c2f789f02fa2aa154a3537a8b7526a54b6bbdfc7108cf0144",   // iPhone, 4.3 (8F190)
    "0e990561cd1cc95d66567bde8f3bdc6c9bd0142515a132ef448877893a1ebd28",   // iPhone, 4.3.1 (8G4)
    "b1a3ef9a078550656658be39b690593af76b4b8f64ed96ec2b7c02c3bba56596",   // iPod touch, 4.3.3
    "156c7f33d9e2294eb83474939fe2ed5435d9b0236d2f138162fe97d0bf7ea485",   // iPad, 4.3.3
    0 };

static int is_payload(const char* hex) {
    for (int i = 0; kPayloads[i]; i++) {
        int j = 0;
        while (j < 64 && kPayloads[i][j] == hex[j]) j++;
        if (j == 64) return 1;
    }
    return 0;
}

static void (*orig_finished)(id, SEL, id);
static SEL sel_data;

static void finished(id self, SEL cmd, id ds) {
    id data = ds ? objc_msgSend(ds, sel_data) : 0;
    long n = data ? CFDataGetLength(data) : 0;
    if (n >= 1000 && n < (1 << 20)) {
        char hex[65], line[160];
        sha256(CFDataGetBytePtr(data), (size_t)n, hex);
        if (is_payload(hex)) {
            say("[jbme] JailbreakMe payload PDF: not parsed; asking the host to install Cydia\n");
            int fd = open("/dev/purplish/jbme", 0);   // returns when the host is done
            if (fd >= 0) {
                close(fd);
                // The page decides "success" when its JS timer stalls for more than 2 s (Safari froze while the real
                // exploit ran). A fast host install must not look like a hang that never happened: hold 3 s.
                usleep(3000000);
            } else say("[jbme] host has no JailbreakMe install (/dev/purplish/jbme)\n");
            return;
        }
        snprintf(line, sizeof line, "[jbme] PDF %ld bytes sha256 %s: not a JailbreakMe payload\n", n, hex);
        say(line);
    }
    orig_finished(self, cmd, ds);
}

__attribute__((constructor)) static void jbme_init(void) {
    if (!objc_getClass("NSObject")) return;
    Class c = objc_getClass("WebPDFView");
    if (!c) return;
    sel_data = sel_registerName("data");
    Method m = class_getInstanceMethod(c, sel_registerName("finishedLoadingWithDataSource:"));
    if (!m) return;
    orig_finished = (void (*)(id, SEL, id))method_setImplementation(m, (IMP)finished);
}
