// cydiaui.dylib: Cydia's install screen with the button it had before iOS 7, on iOS 6 and older, and its @2x logo
// and package icons at their size on iOS 3. The same code as the CydiaButtonReturns tweak (JailbreakTweaks repo),
// built into Purplish: the host seeds it to /usr/lib/purplish/cydiaui.dylib on iOS 3-6 and inserts it into
// /Applications/Cydia.app/Cydia only (IOSUSER_EXEC_ENV, apprt/mac/host.mm and apprt/ios/main.mm seed_cydia_ui), so
// no Substrate is needed. Fat armv6 + armv7 (apprt/ios/guest/build.sh). Where the tweak is installed too, both
// add the same style.
//
// Tweak notes, unchanged:
// Cydia 1.1 draws its confirm and progress screens as web pages from https://cydia.saurik.com/ui/ios~<device>/1.1/.
// Their shared stylesheet (/cytyle/) still has a pre-iOS 7 "faux" look, picked by the iOS version in the user agent
// (class cytyle-faux on <html>). The progress page's own inline style does not: since the iOS 7 redesign its
// "Return to Cydia" / "Close Window" button is a flat white outline on every iOS. This tweak gives each of Cydia's
// web views a WebKit user stylesheet that draws that button as the glossy black button of the old screens, only on
// the faux pages, so on iOS 7 and later nothing changes.
//
// Loaded into Cydia by Substrate (CydiaButtonReturns.plist filters on com.saurik.Cydia). It uses no Substrate API:
// the one hook is -[UIWebView initWithFrame:] through the Objective-C runtime. Built without an SDK (see build.sh),
// so the few runtime declarations it needs are below.
typedef unsigned int uint32_t;
typedef signed char BOOL;
typedef struct objc_class* Class;
typedef struct objc_object* id;
typedef struct objc_selector* SEL;
typedef struct objc_method* Method;
typedef void (*IMP)(void);
typedef struct { float x, y, w, h; } Rect;   // CGRect on 32-bit ARM

Class objc_getClass(const char*);
SEL sel_registerName(const char*);
Method class_getInstanceMethod(Class, SEL);
Method class_getClassMethod(Class, SEL);
IMP method_setImplementation(Method, IMP);
id objc_msgSend(id, SEL, ...);
int write(int, const void*, unsigned long);
unsigned long strlen(const char*);

static void say(const char* s) { write(2, s, strlen(s)); }

// The old button (Cydia 1.0's native one and 1.1's pages up to iOS 6): a black glass rounded rect with a grey rim, a
// lighter upper half and bold white 22px text. #escape > a#button exists only on the progress page; cytyle-faux is set
// by Cydia's own cytyle.js when the user agent says iOS 6 or older.
static const char kCss[] =
    "html.cytyle-faux #escape>a#button{"
    "-webkit-box-sizing:border-box!important;width:300px!important;height:50px!important;padding:0!important;"
    "margin:0 auto!important;line-height:46px!important;border:2px solid #000!important;"
    "-webkit-border-radius:12px!important;"
    "-webkit-box-shadow:0 0 0 1px #747474,inset 0 1px 0 rgba(255,255,255,.28)!important;"
    "background:-webkit-gradient(linear,left top,left bottom,from(#555),color-stop(.5,#262626),color-stop(.5,#0b0b0b),"
    "to(#000))!important;"
    "color:#fff!important;font-family:Helvetica!important;font-size:22px!important;font-weight:bold!important;"
    "text-shadow:0 -1px 0 #000!important;text-decoration:none!important;-webkit-tap-highlight-color:rgba(0,0,0,0)!important}"
    "html.cytyle-faux #escape>a#button:active{"
    "background:-webkit-gradient(linear,left top,left bottom,from(#3a3a3a),color-stop(.5,#161616),color-stop(.5,#000),"
    "to(#000))!important}"
    // The home page logo and package icons are @2x images sized with the unprefixed background-size, which WebKit
    // before Safari 5 (iOS 3, iOS 4.0/4.1) drops: they drew at twice their size on 1x screens. Same values, prefixed.
    "html.cytyle-faux #logo{-webkit-background-size:59px 60px}"
    "html.cytyle-flat #logo{-webkit-background-size:60px 60px}"
    "div.cytyle-app>div.icon{-webkit-background-size:64px 64px}";

static id g_css;   // NSString of kCss, retained for the life of the process
static id (*init_orig)(id, SEL, Rect);
static SEL s_documentView, s_webView, s_groupName, s_setGroupName, s_add, s_add532;
static int g_added, g_said;
static const char kGroup[] = "com.olliemunday.cydiabuttonreturns";

// Each web view's WebView joins one page group, and that group gets the stylesheet once, as a user-level sheet
// (WebKit's +[WebView _addUserStyleSheetToGroup:...], the API Safari extensions use; the WebPreferences user
// stylesheet setters are no-ops in iOS WebKit). User-level !important beats the page's own rules.
static void style(id web) {
    if (!web) return;
    if (!g_css) {   // not in the constructor: inserted dylibs run before Foundation is set up (Cydia would crash at launch)
        g_css = objc_msgSend((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), kCss);
        if (!g_css) return;
        objc_msgSend(g_css, sel_registerName("retain"));
    }
    id doc = objc_msgSend(web, s_documentView);
    id wv = doc ? objc_msgSend(doc, s_webView) : 0;
    Class wvc = objc_getClass("WebView"), world = objc_getClass("WebScriptWorld");
    if (!wv || !wvc || !world) return;
    int has = (int)(long)objc_msgSend((id)wvc, sel_registerName("respondsToSelector:"), s_add);
    int has532 = !has && (int)(long)objc_msgSend((id)wvc, sel_registerName("respondsToSelector:"), s_add532);
    if (!has && !has532) return;   // older WebKit (iOS 3): the page loads add the style (old_* below)
    id group = objc_msgSend((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), kGroup);
    id cur = objc_msgSend(wv, s_groupName);
    if (!cur || !objc_msgSend(cur, sel_registerName("isEqualToString:"), group)) objc_msgSend(wv, s_setGroupName, group);
    if (g_added) return;
    g_added = 1;
    id w = objc_msgSend((id)world, sel_registerName("world"));
    if (has) objc_msgSend((id)wvc, s_add, group, w, g_css, (id)0, (id)0, (id)0, 0);   // all frames
    else objc_msgSend((id)wvc, s_add532, group, w, g_css, (id)0, (id)0, (id)0);
    say("[cydiaui] Cydia web views: pre-iOS 7 progress button\n");
}

// iOS 3's WebKit (528) has no user stylesheets (no WebScriptWorld, no _addUserStyleSheetToGroup). There each page
// gets the same CSS as a <style> at the end of its <head>: UIWebView is its WebView's frame load delegate (Cydia's
// CyteWebView subclass calls super), so when a frame's window object is cleared for a new document, a
// DOMContentLoaded listener is added that appends it, and the finished load adds it too if that was missed. An
// author sheet, last in the document: its !important rules still beat the page's own. kCss has no ' or \, so it can
// sit in a JS string as is.
static const char kJsHead[] =
    "(function(){var d=document;var f=function(){if(d.getElementById('cbr-style'))return;"
    "var h=d.getElementsByTagName('head')[0]||d.documentElement;if(!h)return;"
    "var s=d.createElement('style');s.id='cbr-style';s.type='text/css';s.appendChild(d.createTextNode('";
static const char kJsTail[] = "'));h.appendChild(s);};";
static id g_js_listen, g_js_now;   // NSStrings: add the listener / add the style now
static void (*clear_orig)(id, SEL, id, id, id);
static void (*finish_orig)(id, SEL, id, id);

static int old_webkit(void) {
    static int v = -1;
    if (v < 0) {
        Class wvc = objc_getClass("WebView");
        v = wvc && !class_getClassMethod(wvc, sel_registerName(
                "_addUserStyleSheetToGroup:world:source:url:whitelist:blacklist:injectedFrames:"))
                && !class_getClassMethod(wvc, sel_registerName(
                "_addUserStyleSheetToGroup:world:source:url:whitelist:blacklist:"));
    }
    return v;
}

static id js(const char* tail) {
    static char buf[sizeof kJsHead + sizeof kCss + sizeof kJsTail + 128];
    char* p = buf;
    for (const char* s = kJsHead; *s; ) *p++ = *s++;
    for (const char* s = kCss; *s; ) *p++ = *s++;
    for (const char* s = kJsTail; *s; ) *p++ = *s++;
    for (const char* s = tail; *s; ) *p++ = *s++;
    *p = 0;
    id r = objc_msgSend((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), buf);
    if (r) objc_msgSend(r, sel_registerName("retain"));
    return r;
}

static void old_run(id window, int now) {
    if (!window) return;
    if (!g_js_listen) {
        g_js_listen = js("d.addEventListener('DOMContentLoaded',f,false);})()");
        g_js_now = js("f();})()");
        if (!g_js_listen || !g_js_now) return;
        say("[cydiaui] Cydia web views: pre-iOS 7 progress button (page style, old WebKit)\n");
    }
    objc_msgSend(window, sel_registerName("evaluateWebScript:"), now ? g_js_now : g_js_listen);
}

static void clear_hook(id self, SEL cmd, id view, id window, id frame) {
    clear_orig(self, cmd, view, window, frame);
    if (old_webkit()) old_run(window, 0);
}

static void finish_hook(id self, SEL cmd, id view, id frame) {
    finish_orig(self, cmd, view, frame);
    if (old_webkit() && frame) old_run(objc_msgSend(frame, sel_registerName("windowObject")), 1);
}

static id init_hook(id self, SEL cmd, Rect frame) {
    id r = init_orig(self, cmd, frame);
    style(r);
    return r;
}

__attribute__((constructor)) static void cbr_init(void) {
    if (!objc_getClass("NSObject")) return;
    Class web = objc_getClass("UIWebView");
    if (!web) return;
    Method m = class_getInstanceMethod(web, sel_registerName("initWithFrame:"));
    if (!m) return;
    s_documentView = sel_registerName("_documentView");
    s_webView = sel_registerName("webView");
    s_groupName = sel_registerName("groupName");
    s_setGroupName = sel_registerName("setGroupName:");
    s_add = sel_registerName("_addUserStyleSheetToGroup:world:source:url:whitelist:blacklist:injectedFrames:");
    s_add532 = sel_registerName("_addUserStyleSheetToGroup:world:source:url:whitelist:blacklist:");
    init_orig = (id (*)(id, SEL, Rect))method_setImplementation(m, (IMP)init_hook);
    Method c = class_getInstanceMethod(web, sel_registerName("webView:didClearWindowObject:forFrame:"));
    if (c) clear_orig = (void (*)(id, SEL, id, id, id))method_setImplementation(c, (IMP)clear_hook);
    Method f = class_getInstanceMethod(web, sel_registerName("webView:didFinishLoadForFrame:"));
    if (f) finish_orig = (void (*)(id, SEL, id, id))method_setImplementation(f, (IMP)finish_hook);
}
