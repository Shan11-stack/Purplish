// Stand-in AppTapp repository for Installer.app on iPhone OS 1.x (see apptapp.h). Plain HTTP/1.0-style server:
// one request per connection, GET only.
#include "net/apptapp.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace net::apptapp {
namespace {

constexpr const char* kHost = "http://iphone.nullriver.com/";
constexpr const char* kInstallerZip = "Installer-2.63.zip";

std::mutex g_mu;
std::string g_dir;

std::string dir() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_dir.empty()) return g_dir;
    if (const char* e = getenv("PURPLISH_APPTAPP_DIR")) return e;
    const char* h = getenv("HOME");
    return std::string(h ? h : "") + "/Library/Application Support/Purplish/apptapp";
}

bool read_file(const std::string& p, std::string* out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream s;
    s << f.rdbuf();
    *out = s.str();
    return true;
}

long long file_size(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) ? (long long)st.st_size : -1;
}

std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else o += c;
    }
    return o;
}

std::string kv(const char* k, const std::string& v) { return std::string("<key>") + k + "</key><string>" + esc(v) + "</string>"; }

// A package's dict with location and size from its zip (zips/<zip>). body: the dict's inner XML (keys and values).
std::string package(const std::string& zip, long long size, const std::string& body) {
    return "<dict>" + kv("location", std::string(kHost) + "zips/" + zip) + kv("size", std::to_string(size)) + body + "</dict>";
}

// <name>.plist next to <name>.zip: the dict's inner XML (between the outermost <dict> and </dict>), without
// location / size (those come from the zip). Empty if the file has no dict.
std::string package_body(const std::string& plist) {
    size_t a = plist.find("<dict>"), b = plist.rfind("</dict>");
    if (a == std::string::npos || b == std::string::npos || b < a) return "";
    std::string in = plist.substr(a + 6, b - a - 6);
    for (const char* key : {"location", "size"}) {   // drop a stale <key>k</key><string>..</string>
        std::string k = std::string("<key>") + key + "</key>";
        size_t p = in.find(k);
        if (p == std::string::npos) continue;
        size_t e = in.find("</string>", p);
        if (e != std::string::npos) in.erase(p, e + 9 - p);
    }
    return in;
}

std::string repository() {
    const std::string d = dir();
    std::string pk;
    long long isz = file_size(d + "/" + kInstallerZip);
    if (isz > 0)
        pk += package(kInstallerZip, isz,
                      kv("bundleIdentifier", "com.nullriver.iphone.Installer") + kv("name", "Installer") +
                      kv("version", "2.63") + kv("category", "System") +
                      kv("description", "This is the package manager you are using :)") +
                      "<key>scripts</key><dict><key>install</key><array><array><string>CopyPath</string>"
                      "<string>Installer.app</string><string>/Applications/Installer.app</string></array></array></dict>"
                      "<key>restartInstaller</key><true/>");
    std::vector<std::string> names;
    if (DIR* dd = opendir(d.c_str())) {
        while (dirent* e = readdir(dd)) {
            std::string n = e->d_name;
            if (n.size() > 6 && n.compare(n.size() - 6, 6, ".plist") == 0) names.push_back(n.substr(0, n.size() - 6));
        }
        closedir(dd);
    }
    std::sort(names.begin(), names.end());
    for (auto& n : names) {
        std::string plist, body;
        long long sz = file_size(d + "/" + n + ".zip");
        if (sz <= 0 || !read_file(d + "/" + n + ".plist", &plist) || (body = package_body(plist)).empty()) continue;
        pk += package(n + ".zip", sz, body);
    }
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE plist PUBLIC \"-//Apple Computer//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
           "<plist version=\"1.0\"><dict><key>info</key><dict>" +
           kv("name", "Nullriver Software") + kv("maintainer", "Nullriver, Inc.") + kv("contact", "support@nullriver.com") +
           kv("url", kHost) + kv("category", "Nullriver") +
           kv("description", "Purplish stand-in for the AppTapp repository (offline since 2008).") +
           "</dict><key>packages</key><array>" + pk + "</array></dict></plist>\n";
}

std::string trusted() {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE plist PUBLIC \"-//Apple Computer//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
           "<plist version=\"1.0\"><array><string>http://iphone.nullriver.com/</string>"
           "<string>http://iphone.nullriver.com</string></array></plist>\n";
}

void reply(int c, int status, const char* type, const std::string& body) {
    std::string out = "HTTP/1.0 " + std::to_string(status) + (status == 200 ? " OK" : " Not Found") +
                      "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) +
                      "\r\nConnection: close\r\n\r\n";
    out += body;
    for (size_t o = 0; o < out.size();) {
        ssize_t n = send(c, out.data() + o, out.size() - o, 0);
        if (n <= 0) break;
        o += (size_t)n;
    }
}

void serve(int c) {
    std::string req;
    char b[4096];
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < (64 << 10)) {
        ssize_t n = recv(c, b, sizeof b, 0);
        if (n <= 0) break;
        req.append(b, (size_t)n);
    }
    std::string line = req.substr(0, req.find("\r\n"));
    size_t sp1 = line.find(' '), sp2 = line.rfind(' ');
    std::string target = sp1 != std::string::npos && sp2 > sp1 ? line.substr(sp1 + 1, sp2 - sp1 - 1) : "/";
    if (size_t q = target.find('?'); q != std::string::npos) target.resize(q);
    if (target.compare(0, 7, "http://") == 0) {   // absolute form
        size_t s = target.find('/', 7);
        target = s == std::string::npos ? "/" : target.substr(s);
    }
    int status = 200;
    const char* type = "text/xml";
    std::string body;
    if (target == "/trusted.plist") {
        body = trusted();
    } else if (target.compare(0, 6, "/zips/") == 0) {
        std::string name = target.substr(6);
        type = "application/zip";
        if (name.empty() || name.find('/') != std::string::npos || name[0] == '.' ||
            name.size() < 5 || name.compare(name.size() - 4, 4, ".zip") != 0 || !read_file(dir() + "/" + name, &body))
            status = 404, type = "text/plain", body = "not found\n";
    } else if (target == "/" || target.empty()) {
        body = repository();
    } else {
        status = 404, type = "text/plain", body = "not found\n";
    }
    fprintf(stderr, "[apptapp] GET %s -> %d, %zu bytes\n", target.c_str(), status, body.size());
    reply(c, status, type, body);
    close(c);
}

uint16_t start() {
    if (const char* e = getenv("PURPLISH_APPTAPP_PORT")) return (uint16_t)atoi(e);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    sockaddr_in a{};
#if defined(__APPLE__)
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t l = sizeof a;
    if (bind(s, (sockaddr*)&a, sizeof a) < 0 || listen(s, 16) < 0 || getsockname(s, (sockaddr*)&a, &l) < 0) { close(s); return 0; }
    std::thread([s] {
        while (true) {
            int c = accept(s, nullptr, nullptr);
            if (c < 0) { if (errno == EINTR) continue; break; }
            std::thread(serve, c).detach();
        }
    }).detach();
    uint16_t port = ntohs(a.sin_port);
    fprintf(stderr, "[apptapp] stand-in repository (Installer.app) on 127.0.0.1:%u, folder %s\n", port, dir().c_str());
    return port;
}

}  // namespace

void set_dir(const std::string& d) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_dir = d;
}

uint16_t port() {
    static const uint16_t p = enabled() ? start() : 0;
    return p;
}

}  // namespace net::apptapp
