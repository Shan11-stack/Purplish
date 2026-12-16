// jbme.dylib: JailbreakMe 3.0 on iOS 4.x, and 2.0 ("Star") on iOS 3.1.x (built armv6 as jbme.armv6.dylib). Inserted into
// MobileSafari and SpringBoard (IOSUSER_EXEC_ENV, set by the host). Not an exploit and it contains none.
// iOS 3.1.x: the site's 3.x page loads its PDF by URL (plain HTTP) in a hidden iframe; the same WebPDFView hook takes it.
// There Safari stays in front and shows 2.0's own alerts (see "iOS 3 Safari" below); no downloading icon.
// JBME_DUMP=1 in SpringBoard's env logs the classes it uses.
// Safari: the page's Install button points a hidden iframe at the site's own PDF (a data: URL), which MobileSafari hands
// to WebKit's WebPDFView. -[WebPDFView finishedLoadingWithDataSource:] is replaced: when the data is one of the site's
// known payload PDFs (SHA-256), the bytes are never given to CoreGraphics (nothing of the PDF is parsed or run). The
// emulator is asked, through /dev/purplish/jbme, to do what the exploit's install stage did (apprt/shared/jbme_install.h:
// Cydia's bootstrap into the overlay, in the background), and Safari closes to the Home screen as it did on a phone.
// SpringBoard: on com.purplish.jbme.start a Cydia icon appears like an App Store download (an SBDownloadingIcon with
// SpringBoard's own progress bar, "Loading..." then "Installing..."), driven by /var/mobile/Media/Purplish/jbme-progress
// (the host, then appinstalld, which waits for inbox/jbme-go: the bar reached "Installing..."). Cydia's boot job then
// registers the app (uicache) and SpringBoard swaps the icon as for a finished App Store download. No respring.
// Any other PDF goes to WebKit unchanged.
typedef unsigned int uint32_t;
// Weak imports: a process that inherits the insert without CoreFoundation (a shell Cydia runs) must still load.
#define WEAK __attribute__((weak_import))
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
WEAK long CFDataGetLength(const void*);
int open(const char*, int, ...);
int close(int);
int write(int, const void*, unsigned long);
unsigned long strlen(const char*);
int snprintf(char*, size_t, const char*, ...);
int usleep(unsigned);
long read(int, void*, unsigned long);
int notify_post(const char*);
void* dlopen(const char*, int);
char* getenv(const char*);
int setenv(const char*, const char*, int);
int unsetenv(const char*);
char* strstr(const char*, const char*);
size_t strlen(const char*);
Class objc_allocateClassPair(Class, const char*, size_t);
void objc_registerClassPair(Class);
BOOL class_addMethod(Class, SEL, IMP, const char*);
IMP class_getMethodImplementation(Class, SEL);
void objc_msgSend_stret(void);
typedef const void* CFTypeRef;
WEAK CFTypeRef CFStringCreateWithCString(const void*, const char*, unsigned);
WEAK CFTypeRef CFArrayCreate(const void*, const void**, long, const void*);
WEAK extern const char kCFTypeArrayCallBacks[];
typedef double CFAbsoluteTime;
WEAK CFAbsoluteTime CFAbsoluteTimeGetCurrent(void);
WEAK CFTypeRef CFRunLoopGetMain(void);
WEAK CFTypeRef CFRunLoopTimerCreate(const void*, CFAbsoluteTime, double, unsigned long, long, void (*)(CFTypeRef, void*), void*);
WEAK void CFRunLoopAddTimer(CFTypeRef, CFTypeRef, CFTypeRef);
WEAK void CFRunLoopTimerInvalidate(CFTypeRef);
WEAK extern const CFTypeRef kCFRunLoopCommonModes;
WEAK CFTypeRef CFNotificationCenterGetDarwinNotifyCenter(void);
WEAK void CFNotificationCenterAddObserver(CFTypeRef, const void*, void (*)(CFTypeRef, void*, CFTypeRef, const void*, CFTypeRef),
                                     CFTypeRef, const void*, long);
typedef struct { float x, y, w, h; } CGRect;
typedef struct objc_ivar* Ivar;
Ivar class_getInstanceVariable(Class, const char*);
long ivar_getOffset(Ivar);
Method* class_copyMethodList(Class, unsigned*);
Ivar* class_copyIvarList(Class, unsigned*);
SEL method_getName(Method);
const char* sel_getName(SEL);
const char* ivar_getName(Ivar);
const char* ivar_getTypeEncoding(Ivar);
const char* method_getTypeEncoding(Method);
Class object_getClass(id);
Class object_setClass(id, Class);
Class class_getSuperclass(Class);
const char* class_getName(Class);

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
    // JailbreakMe 2.0 ("Star", 2010): /_/<model>_<firmware>.pdf from the iOS 3 page, loaded by URL in a hidden iframe.
    // The page guesses the model from a SunSpider timing, so any of these may come to any device.
    "6ddc278427ac6da8eef08e83ba8e026e1fcdd6e068808ad8d5d8dc53f3d72142",   // iPod1,1 3.1.2
    "c0201ea7f66e7190b5d498b793464808347f3e1aa4a3c34bccfb9d5793cb7bcc",   // iPod1,1 3.1.3
    "03b7720ef55eba401cb7cfbd0510bc520bf1263bf056181673ff9bfcb04ee82d",   // iPod2,1 3.1.2
    "8bf09f4dd41478f817e72fc2ff81dc4751ae587ec9b8cb2133f5a48ff16a99f5",   // iPod2,1 3.1.3
    "d5712f02d3b037fcb38ba0d854acb58db2cfbfb9d212e902ace56f411b191fd9",   // iPod3,1 3.1.2
    "d0d7fca5e4ad7d204fe707f1bfc14549404ab8cdb635419210f5558915b1580c",   // iPod3,1 3.1.3
    "b2dc8d3360703c0a3b027777a34067e3578a07d1b6359e844204bddcfd742fc7",   // iPhone1,x 3.1.2
    "c51ccb22af6c2588838646be8d0aa314c1e0deac1af9d8c37547533b27129680",   // iPhone1,x 3.1.3
    "f2bb493a469cc30e917e6fb5ac8d00939f78cefb2b960a3afcb66a0451743ced",   // iPhone2,1 3.1.2
    "7eb4a5e8bbaeaa4e25a71faf4f4e2868f73efef2674b5fb84b2afcaeec296102",   // iPhone2,1 3.1.3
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

static id msg0(id o, const char* sel) { return objc_msgSend(o, sel_registerName(sel)); }
static CFTypeRef str(const char* s) { return CFStringCreateWithCString(0, s, 0x08000100); }

static int ios3(void);
static void begin3(void);
static void touch(const char* path) { int fd = open(path, 0x601, 0644); if (fd >= 0) close(fd); }
int unlink(const char*);
#define INBOX "/var/mobile/Media/Purplish/inbox"

static void finished(id self, SEL cmd, id ds) {
    id data = ds ? objc_msgSend(ds, sel_data) : 0;
    long n = data ? CFDataGetLength(data) : 0;
    if (n >= 1000 && n < (1 << 20)) {
        char hex[65], line[160];
        sha256(CFDataGetBytePtr(data), (size_t)n, hex);
        if (is_payload(hex)) {
            say("[jbme] JailbreakMe payload PDF: not parsed; asking the host to install Cydia\n");
            if (ios3()) {   // 2.0: Safari holds the unpack until its Downloading... bar is full (Cancel works till then)
                unlink(INBOX "/jbme-cancel");
                touch(INBOX "/jbme-hold");
            }
            int fd = open("/dev/purplish/jbme", 0);   // the host starts the install and returns
            if (fd < 0) { unlink(INBOX "/jbme-hold"); say("[jbme] host has no JailbreakMe install (/dev/purplish/jbme)\n"); return; }
            close(fd);
            notify_post("com.purplish.jbme.start");   // SpringBoard: the downloading Cydia icon (iOS 4), the icon (iOS 3)
            if (ios3()) { begin3(); return; }
            // Safari goes back to the Home screen, where Cydia is coming in, as if Home were pressed (it stays in the
            // background; nothing is killed). This runs on WebKit's thread: UIKit only on the main one.
            ((void (*)(id, SEL, SEL, id, BOOL))objc_msgSend)(msg0((id)objc_getClass("UIApplication"), "sharedApplication"),
                sel_registerName("performSelectorOnMainThread:withObject:waitUntilDone:"), sel_registerName("suspend"), 0, 0);
            return;
        }
        snprintf(line, sizeof line, "[jbme] PDF %ld bytes sha256 %s: not a JailbreakMe payload\n", n, hex);
        say(line);
    }
    orig_finished(self, cmd, ds);
}

// ---- SpringBoard: the downloading Cydia icon ----
static const char* const kLeaf = "com.purplish.jbme.download.cydia";   // the placeholder's leaf identifier
static const char* const kCydia = "com.saurik.Cydia";
static id icon;              // PurplishJBMEIcon, while it is on the Home screen
static id bar;               // its SBDownloadingProgressBar (the icon's own _progressView, or one added here)
static float shown;          // what the bar shows: eases toward the real progress, a download's pace
static int phase;            // 0 loading, 1 installing, 2 done (swap), 3 failed
static int had_art;
static int home_ticks;       // ticks the Home screen has shown (no app in front) since the download began
static CFTypeRef timer;
static IMP super_image;
// iOS 3 SpringBoard: downloading icons are keyed by display identifier (no leaf identifiers), the icon is itself the
// view (no iconImageView), its art comes from -download:loadedArtworkImage:, and the Home pages live on SBIconModel.
static BOOL responds(id o, const char* sel) {
    return o && ((BOOL (*)(id, SEL, SEL))objc_msgSend)(o, sel_registerName("respondsToSelector:"), sel_registerName(sel));
}

static int read_progress(int* permille, char* st, int n) {
    char b[64];
    int fd = open("/var/mobile/Media/Purplish/jbme-progress", 0);
    if (fd < 0) return 0;
    long k = read(fd, b, sizeof b - 1);
    close(fd);
    if (k <= 0) return 0;
    b[k] = 0;
    int v = 0, i = 0;
    while (b[i] >= '0' && b[i] <= '9') v = v * 10 + (b[i++] - '0');
    while (b[i] == ' ') i++;
    int j = 0;
    while (b[i] > ' ' && j < n - 1) st[j++] = b[i++];
    st[j] = 0;
    *permille = v;
    return 1;
}
static int same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int has_art(void) { int fd = open("/Applications/Cydia.app/icon.png", 0); if (fd < 0) return 0; close(fd); return 1; }

static id icon_name(id self, SEL cmd) {
    static CFTypeRef loading, installing;
    if (!loading) { loading = str("Loading\xE2\x80\xA6"); installing = str("Installing\xE2\x80\xA6"); }
    return (id)(phase >= 1 && shown >= 0.89f ? installing : loading);
}
// Cydia's own art once the bootstrap has put it on disk (App Store downloads also show their artwork); before that,
// SpringBoard's blank placeholder.
static id icon_image(id self, SEL cmd, int fmt) {
    if (has_art()) {
        id img = objc_msgSend((id)objc_getClass("UIImage"), sel_registerName("imageWithContentsOfFile:"), str("/Applications/Cydia.app/icon.png"));
        if (img) {
            id out = ((id (*)(id, SEL, int, BOOL))objc_msgSend)(img, sel_registerName("_applicationIconImageForFormat:precomposed:"), fmt, 0);
            // Dimmed while it downloads, as App Store downloads are.
            if (out) return ((id (*)(id, SEL, id, float))objc_msgSend)(self, sel_registerName("darkenedIconImage:alpha:"), out, 0.5f);
        }
    }
    return ((id (*)(id, SEL, int))super_image)(self, cmd, fmt);
}
static float icon_progress(id self, SEL cmd) { return shown; }
static void icon_launch(id self, SEL cmd) {}
static BOOL icon_no(id self, SEL cmd) { return 0; }

static void finish(void) {
    if (timer) { CFRunLoopTimerInvalidate(timer); timer = 0; }
    id model = msg0((id)objc_getClass("SBIconModel"), "sharedInstance");
    id ctl = msg0((id)objc_getClass("SBIconController"), "sharedInstance");
    const void* leaf[1] = { str(kLeaf) };
    const void* app[1] = { str(kCydia) };
    CFTypeRef leafs = CFArrayCreate(0, leaf, 1, kCFTypeArrayCallBacks), apps = CFArrayCreate(0, app, 1, kCFTypeArrayCallBacks);
    // uicache (in Cydia's boot job) registers Cydia and SpringBoard's own download completion swaps the icon (same
    // bundle id); this is the fallback when it did not.
    id still = objc_msgSend(model, sel_registerName("leafIconForIdentifier:"), str(kLeaf));
    if (phase == 2 && !still) say("[jbme] Cydia installed\n");
    else if (phase == 2) {
        // As for a finished App Store download: SpringBoard loads the new application, then puts its icon where the
        // downloading one was.
        id appc = msg0((id)objc_getClass("SBApplicationController"), "sharedInstance");
        ((void (*)(id, SEL, CFTypeRef, BOOL, BOOL, BOOL))objc_msgSend)(appc, sel_registerName("loadApplicationsAndIcons:reveal:popIn:reloadAllIcons:"),
                                                                     apps, 0, 0, 0);
        ((void (*)(id, SEL, CFTypeRef, CFTypeRef))objc_msgSend)(model, sel_registerName("replaceDownloadingIconIdentifiers:withAppIconIdentifiers:"),
                                                               leafs, apps);
        say("[jbme] Cydia installed: downloading icon replaced\n");
    } else {
        ((void (*)(id, SEL, id, BOOL))objc_msgSend)(ctl, sel_registerName("removeIcon:animate:"), icon, 1);
        objc_msgSend(model, sel_registerName("removeIcon:"), icon);
        say("[jbme] Cydia install failed: downloading icon removed\n");
    }
    icon = 0; bar = 0;
}

static void turn_to_icon(void) {
    id app = msg0((id)objc_getClass("UIApplication"), "sharedApplication");
    id ctl = msg0((id)objc_getClass("SBIconController"), "sharedInstance");
    // The Home screen's pages are the root folder's icon lists (iOS 4.3: SBRootFolder, from SBIconModel).
    id model = msg0((id)objc_getClass("SBIconModel"), "sharedInstance");
    id root = responds(model, "rootFolder") ? msg0(model, "rootFolder") : 0;
    if (!responds(app, "_accessibilityFrontMostApplication") || !responds(root, "listContainingIcon:") ||
        !responds(root, "indexOfIconList:") || !responds(ctl, "currentIconListIndex") ||
        !responds(ctl, "scrollToIconListAtIndex:animate:")) {
        say("[jbme] this SpringBoard has no page lookup: Home screen not turned to Cydia\n");
        home_ticks = 25;
        return;
    }
    if (msg0(app, "_accessibilityFrontMostApplication")) { home_ticks = 0; return; }   // an app (Safari) is still in front
    if (++home_ticks < 5) return;
    // SpringBoard's page index changes only when the scroll animation ends: a turn gets a second to land before
    // the page is checked again (each re-issued scroll restarted the animation, a judder).
    static int turned_at;
    if (home_ticks == 5) turned_at = 0;
    if (turned_at && home_ticks - turned_at < 10) return;
    id list = objc_msgSend(root, sel_registerName("listContainingIcon:"), icon);
    if (!list) { if (home_ticks == 5) say("[jbme] Cydia's icon is on no Home screen page yet\n"); return; }
    int want = ((int (*)(id, SEL, id))objc_msgSend)(root, sel_registerName("indexOfIconList:"), list);
    int now = ((int (*)(id, SEL))objc_msgSend)(ctl, sel_registerName("currentIconListIndex"));
    if (want < 0 || want > 64 || want == now) return;   // NSNotFound: not on an icon page (the dock)
    ((void (*)(id, SEL, int, BOOL))objc_msgSend)(ctl, sel_registerName("scrollToIconListAtIndex:animate:"), want, 1);
    turned_at = home_ticks;
    char line[96];
    snprintf(line, sizeof line, "[jbme] Home screen page %d -> %d (Cydia's)\n", now, want);
    say(line);
}

static void tick(CFTypeRef t, void* info) {
    if (!icon) return;
    int pm = 0;
    char st[32] = "";
    if (read_progress(&pm, st, sizeof st)) {
        if (same(st, "failed")) { phase = 3; finish(); return; }
        int ph = same(st, "done") ? 2 : same(st, "installing") ? 1 : 0;
        if (ph == 1 && phase == 0 && shown >= 0.89f) {   // the bar got there first: the label changes now
            phase = ph;
            msg0(icon, "updateDisplayName");
            if (responds(icon, "updateLabel")) msg0(icon, "updateLabel");
        }
        if (ph > phase) phase = ph;
    }
    // A download's pace: the bar eases toward the real figure (at most 8% a second), so a fast host unpack still
    // reads as a download. "Installing..." holds near full until Cydia's boot job is done.
    float target = phase == 0 ? (pm > 850 ? 850 : pm) / 850.0f * 0.9f : phase == 1 ? 0.97f : 1.0f;
    float step = 0.1f * 0.08f, was = shown;
    shown = shown + (target - shown > step ? step : target > shown ? target - shown : 0);
    static long off_progress = -1, off_view = -1;
    if (off_progress < 0) {
        Ivar a = class_getInstanceVariable(objc_getClass("SBDownloadingIcon"), "_progress");
        Ivar b = class_getInstanceVariable(objc_getClass("SBDownloadingIcon"), "_progressView");
        off_progress = a ? ivar_getOffset(a) : 0;
        off_view = b ? ivar_getOffset(b) : 0;
    }
    if (off_progress) *(float*)((char*)icon + off_progress) = shown;
    id own = off_view ? *(id*)((char*)icon + off_view) : 0;   // SpringBoard's bar, when the icon made one
    if (own && own != bar) {
        if (bar) msg0(bar, "removeFromSuperview");
        bar = own;
    }
    if (bar) {
        ((void (*)(id, SEL, float))objc_msgSend)(bar, sel_registerName("setProgress:"), shown);
        msg0(bar, "updateFill");
    }
    if ((was < 0.89f) != (shown < 0.89f)) {   // "Loading..." -> "Installing...": appinstalld may run Cydia's boot job now
        msg0(icon, "updateDisplayName");   // SBDownloadingIcon caches its label text
        if (responds(icon, "updateLabel")) msg0(icon, "updateLabel");   // iOS 4 (iOS 3: updateDisplayName redraws it)
        int fd = open("/var/mobile/Media/Purplish/inbox/jbme-go", 0x601, 0644);
        if (fd >= 0) close(fd);
    }
    // The icon was added while Safari was still in front, so SpringBoard's scrollToList did not stick (closing Safari
    // brings back the page it was opened from): once the Home screen has shown for half a second, turn to the page
    // Cydia landed on, as an App Store download does. Checked for two seconds, then left to the user.
    if (home_ticks < 25) turn_to_icon();
    if (!had_art && has_art()) { had_art = 1; msg0(icon, "reloadIconImage"); }
    if (phase == 2 && shown >= 0.97f) finish();
}

// ---- iOS 3 Safari: JailbreakMe 2.0's own alerts ----
// 2.0's installer ran inside MobileSafari and Safari stayed in front: "Downloading..." (Cancel), "Jailbreaking...",
// then "Cydia has been added to the home screen." The bars follow jbme-progress (the host: 0-300 the bootstrap
// download, 300-850 the unpack; appinstalld: 900 Cydia's boot job, 1000 done), eased to a download's pace. The host
// waits for inbox/jbme-hold to go before it unpacks: Safari removes it when its Downloading bar is full, and Cancel
// before that leaves inbox/jbme-cancel, which stops the install. Entering "Jailbreaking..." lets appinstalld run
// Cydia's boot job (inbox/jbme-go, which SpringBoard's bar sends on iOS 4).
static id ui3, alert3, pbar3;
static int stage3;   // 0 downloading, 1 jailbreaking, 2 done, 3 cancelled/failed
static float shown3;
static CFTypeRef timer3;

static int ios3(void) {
    static int v = -1;
    if (v < 0) {
        id ver = msg0(msg0((id)objc_getClass("UIDevice"), "currentDevice"), "systemVersion");
        const char* c = ver ? (const char*)msg0(ver, "UTF8String") : 0;
        v = c && c[0] == '3';
    }
    return v;
}
static void stop3(void) { if (timer3) { CFRunLoopTimerInvalidate(timer3); timer3 = 0; } }
static void show3(const char* title, const char* msg, const char* button, int with_bar) {
    if (alert3) ((void (*)(id, SEL, long, BOOL))objc_msgSend)(alert3, sel_registerName("dismissWithClickedButtonIndex:animated:"), 0, 0);
    alert3 = ((id (*)(id, SEL, CFTypeRef, CFTypeRef, id, CFTypeRef, id))objc_msgSend)(
        msg0((id)objc_getClass("UIAlertView"), "alloc"), sel_registerName("initWithTitle:message:delegate:cancelButtonTitle:otherButtonTitles:"),
        str(title), str(msg), ui3, button ? str(button) : 0, 0);
    pbar3 = 0;
    if (with_bar) {
        pbar3 = ((id (*)(id, SEL, long))objc_msgSend)(msg0((id)objc_getClass("UIProgressView"), "alloc"),
                                                     sel_registerName("initWithProgressViewStyle:"), 0);
        objc_msgSend(alert3, sel_registerName("addSubview:"), pbar3);
    }
    msg0(alert3, "show");
    if (pbar3) {   // under the message, where 2.0 had it (the message's blank lines make the room)
        CGRect b, f;
        ((void (*)(CGRect*, id, SEL))objc_msgSend_stret)(&b, alert3, sel_registerName("bounds"));
        f.w = 100; f.h = 9; f.x = (b.w - f.w) / 2; f.y = 88;
        ((void (*)(id, SEL, CGRect))objc_msgSend)(pbar3, sel_registerName("setFrame:"), f);
    }
}
static void tick3(CFTypeRef t, void* info) {
    int pm = 0;
    char st[32] = "";
    read_progress(&pm, st, sizeof st);
    if (same(st, "failed")) {
        stop3();
        unlink(INBOX "/jbme-hold");
        if (stage3 < 2) show3("Jailbreak failed.", "Cydia could not be installed.", "OK", 0);
        stage3 = 3;
        say("[jbme] install failed\n");
        return;
    }
    float target, step;
    if (stage3 == 0) { target = (pm > 300 ? 300 : pm) / 300.0f; step = 0.03f; }
    else { target = pm >= 1000 ? 1.0f : pm >= 850 ? 0.9f : pm > 300 ? (pm - 300) / 550.0f * 0.85f : 0; step = 0.015f; }
    shown3 = shown3 + (target - shown3 > step ? step : target > shown3 ? target - shown3 : 0);
    if (pbar3) ((void (*)(id, SEL, float))objc_msgSend)(pbar3, sel_registerName("setProgress:"), shown3);
    if (shown3 < 1.0f) return;
    if (stage3 == 0) {
        stage3 = 1; shown3 = 0;
        show3("Jailbreaking...", "Sit tight.\n", 0, 1);
        unlink(INBOX "/jbme-hold");
        touch(INBOX "/jbme-go");
        say("[jbme] Jailbreaking...\n");
    } else if (stage3 == 1 && same(st, "done")) {
        stage3 = 2;
        stop3();
        show3("Cydia has been added to the home screen.", "Have fun!", "OK", 0);
        say("[jbme] Cydia has been added to the home screen\n");
    }
}
// The alerts' delegate: Cancel on "Downloading..." stops the install.
static void clicked3(id self, SEL cmd, id alert, long index) {
    if (alert != alert3) return;
    alert3 = 0; pbar3 = 0;
    if (stage3 != 0) return;
    stage3 = 3;
    stop3();
    touch(INBOX "/jbme-cancel");
    unlink(INBOX "/jbme-hold");
    say("[jbme] cancelled\n");
}
static void begin3_main(id self, SEL cmd) {
    stage3 = 0; shown3 = 0;
    show3("Downloading...", "This might take a while.\n\n\n", "Cancel", 1);
    stop3();
    timer3 = CFRunLoopTimerCreate(0, CFAbsoluteTimeGetCurrent() + 0.1, 0.1, 0, 0, tick3, 0);
    CFRunLoopAddTimer(CFRunLoopGetMain(), timer3, kCFRunLoopCommonModes);
}
// Called on WebKit's thread: UIKit only on the main one.
static void begin3(void) {
    static Class k;
    if (!k) {
        k = objc_allocateClassPair(objc_getClass("NSObject"), "PurplishJBMEAlerts", 0);
        class_addMethod(k, sel_registerName("alertView:clickedButtonAtIndex:"), (IMP)clicked3, "v16@0:4@8l12");
        class_addMethod(k, sel_registerName("begin"), (IMP)begin3_main, "v8@0:4");
        objc_registerClassPair(k);
        ui3 = msg0(msg0((id)k, "alloc"), "init");
    }
    ((void (*)(id, SEL, SEL, id, BOOL))objc_msgSend)(ui3, sel_registerName("performSelectorOnMainThread:withObject:waitUntilDone:"),
                                                     sel_registerName("begin"), 0, 0);
}

// iOS 3 SpringBoard: no downloading icon (Safari shows the progress). Once the install is done, Cydia's icon is
// added if uicache's own SpringBoard update did not add it.
static CFTypeRef watch3;
static void tick_sb3(CFTypeRef t, void* info) {
    int pm = 0;
    char st[32] = "";
    if (!read_progress(&pm, st, sizeof st) || !(same(st, "done") || same(st, "failed"))) return;
    CFRunLoopTimerInvalidate(watch3); watch3 = 0;
    if (same(st, "failed")) return;
    id model = msg0((id)objc_getClass("SBIconModel"), "sharedInstance");
    if (objc_msgSend(model, sel_registerName("iconForDisplayIdentifier:"), str(kCydia))) { say("[jbme] Cydia installed\n"); return; }
    const void* app[1] = { str(kCydia) };
    CFTypeRef apps = CFArrayCreate(0, app, 1, kCFTypeArrayCallBacks);
    ((void (*)(id, SEL, CFTypeRef, BOOL, BOOL))objc_msgSend)(msg0((id)objc_getClass("SBApplicationController"), "sharedInstance"),
                                                         sel_registerName("loadApplicationsAndIcons:reveal:popIn:"), apps, 0, 0);
    say("[jbme] Cydia installed: icon added\n");
}

static void start(CFTypeRef center, void* observer, CFTypeRef name, const void* object, CFTypeRef info) {
    if (icon) return;
    if (!class_getInstanceMethod(objc_getClass("SBDownloadingIcon"), sel_registerName("initWithLeafIdentifier:"))) {   // iOS 3
        if (watch3) return;
        watch3 = CFRunLoopTimerCreate(0, CFAbsoluteTimeGetCurrent() + 0.5, 0.5, 0, 0, tick_sb3, 0);
        CFRunLoopAddTimer(CFRunLoopGetMain(), watch3, kCFRunLoopCommonModes);
        return;
    }
    Class base = objc_getClass("SBDownloadingIcon");
    static Class k;
    if (!k && base) {
        k = objc_allocateClassPair(base, "PurplishJBMEIcon", 0);
        super_image = class_getMethodImplementation(base, sel_registerName("generateIconImage:"));
        class_addMethod(k, sel_registerName("displayName"), (IMP)icon_name, "@8@0:4");
        class_addMethod(k, sel_registerName("_realDisplayName"), (IMP)icon_name, "@8@0:4");
        class_addMethod(k, sel_registerName("generateIconImage:"), (IMP)icon_image, "@12@0:4i8");
        class_addMethod(k, sel_registerName("progress"), (IMP)icon_progress, "f8@0:4");
        class_addMethod(k, sel_registerName("launch"), (IMP)icon_launch, "v8@0:4");
        class_addMethod(k, sel_registerName("allowsUninstall"), (IMP)icon_no, "c8@0:4");
        objc_registerClassPair(k);
    }
    if (!k) { say("[jbme] no SBDownloadingIcon in this SpringBoard\n"); return; }
    phase = 0; shown = 0; home_ticks = 0; had_art = has_art();
    icon = objc_msgSend(msg0((id)k, "alloc"), sel_registerName("initWithLeafIdentifier:"), str(kLeaf));
    objc_msgSend(icon, sel_registerName("setApplicationBundleID:"), str(kCydia));
    id model = msg0((id)objc_getClass("SBIconModel"), "sharedInstance");
    id ctl = msg0((id)objc_getClass("SBIconController"), "sharedInstance");
    objc_msgSend(model, sel_registerName("addIcon:"), icon);
    ((void (*)(id, SEL, id, BOOL, BOOL, BOOL))objc_msgSend)(ctl, sel_registerName("addNewIconToDesignatedLocation:animate:scrollToList:saveIconState:"),
                                                          icon, 1, 1, 0);
    // SpringBoard's own download bar, at the place SBDownloadingIcon puts it.
    id iv = msg0(icon, "iconImageView");
    CGRect b, f;
    ((void (*)(CGRect*, id, SEL))objc_msgSend_stret)(&b, iv, sel_registerName("bounds"));
    Class pb = objc_getClass("SBDownloadingProgressBar");
    ((void (*)(CGRect*, id, SEL, CGRect))objc_msgSend_stret)(&f, (id)pb, sel_registerName("defaultFrameForIconBounds:"), b);
    bar = ((id (*)(id, SEL, CGRect))objc_msgSend)(msg0((id)pb, "alloc"), sel_registerName("initWithFrame:"), f);
    objc_msgSend(iv, sel_registerName("addSubview:"), bar);
    timer = CFRunLoopTimerCreate(0, CFAbsoluteTimeGetCurrent() + 0.1, 0.1, 0, 0, tick, 0);
    CFRunLoopAddTimer(CFRunLoopGetMain(), timer, kCFRunLoopCommonModes);
    say("[jbme] downloading Cydia icon on the Home screen\n");
}

// SpringBoard's children (apps, and the shells Cydia runs through cydo) inherit its environment: take this dylib out
// of DYLD_INSERT_LIBRARIES, keeping any other inserted library.
static void drop_from_insert(void) {
    static const char me[] = "/usr/lib/purplish/jbme.dylib";
    const char* v = getenv("DYLD_INSERT_LIBRARIES");
    if (!v || !strstr(v, me)) return;
    char buf[1024];
    size_t n = 0;
    for (const char* p = v; *p && n < sizeof buf - 1;) {
        const char* e = p;
        while (*e && *e != ':') e++;
        size_t len = (size_t)(e - p);
        int mine = len == sizeof me - 1 && strstr(p, me) == p;
        if (!mine && len && n + len + 1 < sizeof buf) {
            if (n) buf[n++] = ':';
            for (size_t i = 0; i < len; i++) buf[n++] = p[i];
        }
        p = *e ? e + 1 : e;
    }
    buf[n] = 0;
    if (n) setenv("DYLD_INSERT_LIBRARIES", buf, 1);
    else unsetenv("DYLD_INSERT_LIBRARIES");
}

static void dump_class(const char* name) {
    Class c = objc_getClass(name);
    char line[300];
    snprintf(line, sizeof line, "[jbmedump] class %s %s\n", name, c ? "" : "MISSING");
    say(line);
    for (int meta = 0; c && meta < 2; meta++) {
        Class k = meta ? object_getClass((id)c) : c;
        unsigned n = 0;
        Method* m = class_copyMethodList(k, &n);
        for (unsigned i = 0; i < n; i++) {
            snprintf(line, sizeof line, "[jbmedump] %s %c%s %s\n", name, meta ? '+' : '-', sel_getName(method_getName(m[i])),
                     method_getTypeEncoding(m[i]));
            say(line);
        }
    }
    unsigned n = 0;
    Ivar* iv = c ? class_copyIvarList(c, &n) : 0;
    for (unsigned i = 0; i < n; i++) {
        snprintf(line, sizeof line, "[jbmedump] %s ivar %s %s @%ld\n", name, ivar_getName(iv[i]), ivar_getTypeEncoding(iv[i]),
                 ivar_getOffset(iv[i]));
        say(line);
    }
    if (c && class_getSuperclass(c)) {
        snprintf(line, sizeof line, "[jbmedump] %s super %s\n", name, class_getName(class_getSuperclass(c)));
        say(line);
    }
}

__attribute__((constructor)) static void jbme_init(void) {
    if (!&CFRunLoopGetMain || !objc_getClass("NSObject")) return;
    if (getenv("JBME_DUMP") && objc_getClass("SpringBoard")) {
        static const char* const k[] = { "SBDownloadingIcon", "SBIcon", "SBApplicationIcon", "SBIconModel", "SBIconController",
                                         "SBIconList", "SBApplicationController", "SBDownloadingProgressBar", "UIApplication", "UIImage", "SBUIController", "SBDisplayStack", "SBApplication", "SpringBoard", 0 };
        for (int i = 0; k[i]; i++) dump_class(k[i]);
    }
    if (objc_getClass("SpringBoard") && objc_getClass("SBDownloadingIcon")) {
        // This dylib names no CoreFoundation dependency (stub link), so its initializer can run before CF's: dlopen
        // runs CF's initializers first.
        if (!dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", 1)) return;
        drop_from_insert();
        CFNotificationCenterAddObserver(CFNotificationCenterGetDarwinNotifyCenter(), 0, start, str("com.purplish.jbme.start"), 0, 4);
        return;
    }
    Class c = objc_getClass("WebPDFView");
    if (!c) return;
    sel_data = sel_registerName("data");
    Method m = class_getInstanceMethod(c, sel_registerName("finishedLoadingWithDataSource:"));
    if (!m) return;
    orig_finished = (void (*)(id, SEL, id))method_setImplementation(m, (IMP)finished);
}
