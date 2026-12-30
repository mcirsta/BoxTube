// The web sign-in on macOS and Linux (bt_chrome.h; how it goes and why: bt_chrome.cpp, the Windows one). The same two steps: a
// plain window on Google's page in an empty profile, then the profile opened headless and its cookies read over two pipes.
// On the Mac a browser goes on running after its last window is closed, so here the windows are watched: once there
// were some and there are none any more, the browser is asked to quit (it then writes its cookies). On Linux it ends with
// its last window, so there its running is watched.
// The person need not close it: a finished sign-in is seen in the profile's files (finished) without touching the browser
// (Google refuses one that is driven). GRACE later, time to
// choose a YouTube profile, it is closed from here. Or at once, when the person says so in BoxTube (chrome_signin_end).
#include "bt_chrome.h"
#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <CoreServices/CoreServices.h>
#include <dlfcn.h>
#else
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#endif
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <poll.h>
#include <spawn.h>
#include <sqlite3.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace {

#ifdef __APPLE__
#define FOUND_NOTE ""
#else
#define FOUND_NOTE ", not from Flatpak or Snap"
#endif
using Clock = std::chrono::steady_clock;
constexpr auto GRACE = std::chrono::seconds(10);
std::atomic<int> g_started{0}, g_readUpTo{0}, g_stopUpTo{0};   // sign-ins are numbered; what was asked for, up to which one
std::atomic<bool> g_reading{false};
void pauseMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

#ifdef __APPLE__
struct Browser { const char* id; const char* name; };
const Browser BROWSERS[] = {{"com.google.Chrome", "Chrome"}, {"com.microsoft.edgemac", "Edge"}, {"com.brave.Browser", "Brave"}, {"com.vivaldi.Vivaldi", "Vivaldi"}};

// The program inside an application, "" if it is not there.
std::string programOf(CFURLRef app) {
  std::string path;
  CFBundleRef b = app ? CFBundleCreate(nullptr, app) : nullptr;
  CFURLRef exe = b ? CFBundleCopyExecutableURL(b) : nullptr;
  char buf[PATH_MAX];
  if (exe && CFURLGetFileSystemRepresentation(exe, true, (UInt8*)buf, sizeof buf) && access(buf, X_OK) == 0) path = buf;
  if (exe) CFRelease(exe);
  if (b) CFRelease(b);
  return path;
}
std::string installed(const Browser& b) {
  CFStringRef id = CFStringCreateWithCString(nullptr, b.id, kCFStringEncodingUTF8);
  CFArrayRef apps = LSCopyApplicationURLsForBundleIdentifier(id, nullptr);
  CFRelease(id);
  std::string path;
  for (CFIndex i = 0; apps && i < CFArrayGetCount(apps) && path.empty(); i++) path = programOf((CFURLRef)CFArrayGetValueAtIndex(apps, i));
  if (apps) CFRelease(apps);
  return path;
}
// The default browser if it is one of them, else the first installed.
std::string findBrowser(std::string& name) {
  std::string def;
  CFURLRef https = CFURLCreateWithString(nullptr, CFSTR("https://www.youtube.com/"), nullptr);
  CFURLRef app = LSCopyDefaultApplicationURLForURL(https, kLSRolesViewer, nullptr);
  CFBundleRef bundle = app ? CFBundleCreate(nullptr, app) : nullptr;
  char buf[256];
  if (bundle && CFBundleGetIdentifier(bundle) && CFStringGetCString(CFBundleGetIdentifier(bundle), buf, sizeof buf, kCFStringEncodingUTF8)) def = buf;
  if (bundle) CFRelease(bundle);
  if (app) CFRelease(app);
  CFRelease(https);
  for (int pass = 0; pass < 2; pass++)
    for (const Browser& b : BROWSERS) {
      if (pass == 0 && strcasecmp(def.c_str(), b.id) != 0) continue;
      const std::string p = installed(b);
      if (!p.empty()) { name = b.name; return p; }
    }
  return "";
}

#else
// By the names their packages install them under; `id`: what the name of the default browser's menu entry then has in it.
// Flatpak and Snap ones are left out: they run closed off, without the pipes and the profile's folder.
struct Browser { const char* id; const char* name; const char* programs[3]; };
const Browser BROWSERS[] = {{"google-chrome", "Chrome", {"google-chrome-stable", "google-chrome", "chrome"}}, {"chromium", "Chromium", {"chromium", "chromium-browser", nullptr}},
                            {"microsoft-edge", "Edge", {"microsoft-edge-stable", "microsoft-edge", nullptr}}, {"brave", "Brave", {"brave-browser-stable", "brave-browser", "brave"}},
                            {"vivaldi", "Vivaldi", {"vivaldi-stable", "vivaldi", nullptr}}};
std::string installed(const Browser& b) {
  const char* path = getenv("PATH");
  for (const char* program : b.programs) {
    std::string dirs = path && *path ? path : "/usr/local/bin:/usr/bin:/bin";
    for (size_t at = 0; program && at <= dirs.size();) {
      const size_t end = std::min(dirs.find(':', at), dirs.size());
      const std::string file = dirs.substr(at, end - at) + "/" + program;
      at = end + 1;
      char real[PATH_MAX];
      if (file[0] != '/' || access(file.c_str(), X_OK) != 0 || !realpath(file.c_str(), real)) continue;
      if (strncmp(file.c_str(), "/snap/", 6) != 0 && strncmp(real, "/snap/", 6) != 0 && strcmp(real, "/usr/bin/snap") != 0) return file;
    }
  }
  return "";
}
// The default browser if it is one of them, else the first installed.
std::string findBrowser(std::string& name) {
  std::string def;
  if (FILE* f = popen("xdg-settings get default-web-browser 2>/dev/null", "r")) { char buf[256]; if (fgets(buf, sizeof buf, f)) def = buf; pclose(f); }
  for (int pass = 0; pass < 2; pass++)
    for (const Browser& b : BROWSERS) {
      if (pass == 0 && def.find(b.id) == std::string::npos) continue;
      const std::string p = installed(b);
      if (!p.empty()) { name = b.name; return p; }
    }
  return "";
}
#endif

#ifdef __APPLE__
// macOS holds a program responsible for what the programs it starts do: the browser changing its own files (its updates)
// was then reported as BoxTube changing another app, and blocked. This makes the browser responsible for itself, as when
// it is opened from the Dock. Not in Apple's headers (browsers and debuggers use it too), so it is looked up. If it
// is missing, or the browser does not come up this way, it is started the plain way: better with macOS's warning than
// not at all (g_plain, until BoxTube is closed).
bool g_plain = false, g_alone = false;   // under chrome_signin's lock; g_alone: the last start was this way
bool standAlone(posix_spawnattr_t* at) {
  using Fn = int (*)(posix_spawnattr_t*, int);
  static const Fn disclaim = (Fn)dlsym(RTLD_DEFAULT, "responsibility_spawnattrs_setdisclaim");
  return disclaim && disclaim(at, 1) == 0;
}
#else
bool g_plain = true, g_alone = false;
#endif

// Starts a program; toChild and fromChild, if given, become its file descriptors 3 and 4. Nothing else of ours is inherited.
pid_t start(const std::vector<std::string>& args, int toChild = -1, int fromChild = -1) {
  std::vector<char*> argv;
  for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
  if (toChild >= 0) { posix_spawn_file_actions_adddup2(&fa, toChild, 3); posix_spawn_file_actions_adddup2(&fa, fromChild, 4); }
  pid_t pid = 0;
  int rc = 0;
#ifndef __APPLE__
  posix_spawn_file_actions_addclosefrom_np(&fa, toChild >= 0 ? 5 : 3);
  posix_spawnattr_t at;
  posix_spawnattr_init(&at);
  sigset_t none; sigemptyset(&none);
  posix_spawnattr_setsigmask(&at, &none); posix_spawnattr_setpgroup(&at, 0);   // a group of its own: stop() reaches what a start script starts
  posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETPGROUP);
  rc = posix_spawn(&pid, argv[0], &fa, &at, argv.data(), environ);
  posix_spawnattr_destroy(&at);
#else
  for (;;) {
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_CLOEXEC_DEFAULT);
    g_alone = !g_plain && standAlone(&at);
    rc = posix_spawn(&pid, argv[0], &fa, &at, argv.data(), environ);
    posix_spawnattr_destroy(&at);
    if (rc == 0 || !g_alone) break;
    g_plain = true;
  }
#endif
  posix_spawn_file_actions_destroy(&fa);
  return rc == 0 ? pid : 0;
}
bool ended(pid_t pid) { int st; const pid_t r = waitpid(pid, &st, WNOHANG); return r == pid || (r < 0 && errno == ECHILD); }
bool waitEnd(pid_t pid, int ms) {
  for (const auto until = Clock::now() + std::chrono::milliseconds(ms); Clock::now() < until; pauseMs(50)) if (ended(pid)) return true;
  return ended(pid);
}
void stop(pid_t pid) {   // asked first, so that it writes its files
#ifdef __APPLE__
  const pid_t whom = pid;
#else
  const pid_t whom = -pid;
#endif
  kill(pid, SIGTERM);
  if (waitEnd(pid, 10000)) return;
  kill(whom, SIGKILL); waitEnd(pid, 5000);
}

#ifdef __APPLE__
// The browser's windows, also minimized or on another desktop. (Owner, layer and size need no permission.)
int windowsOf(pid_t pid) {
  CFArrayRef all = CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID);
  int n = 0;
  for (CFIndex i = 0; all && i < CFArrayGetCount(all); i++) {
    CFDictionaryRef w = (CFDictionaryRef)CFArrayGetValueAtIndex(all, i);
    auto number = [&](CFStringRef key) { int v = -1; CFNumberRef x = (CFNumberRef)CFDictionaryGetValue(w, key); if (x) CFNumberGetValue(x, kCFNumberIntType, &v); return v; };
    CGRect r = CGRectZero;
    CFDictionaryRef bounds = (CFDictionaryRef)CFDictionaryGetValue(w, kCGWindowBounds);
    if (number(kCGWindowOwnerPID) != pid || number(kCGWindowLayer) != 0) continue;
    if (bounds) CGRectMakeWithDictionaryRepresentation(bounds, &r);
    if (r.size.width >= 200 && r.size.height >= 150) n++;
  }
  if (all) CFRelease(all);
  return n;
}
ssize_t give(int fd, const char* p, size_t n) { return write(fd, p, n); }
#else
int windowsOf(pid_t) { return 1; }   // it runs as long as it has one
ssize_t give(int fd, const char* p, size_t n) { return send(fd, p, n, MSG_NOSIGNAL); }
#endif

struct Devtools {
  int to = -1, from = -1, nextId = 1;
  std::string buffer;
  // The answer to one command (events in between are skipped); "" when the browser is gone or after timeoutMs.
  std::string call(const std::string& method, int timeoutMs) {
    const int id = nextId++;
    std::string msg = "{\"id\":" + std::to_string(id) + ",\"method\":\"" + method + "\",\"params\":{}}";
    msg.push_back('\0');
    for (size_t at = 0; at < msg.size();) {
      const ssize_t n = give(to, msg.data() + at, msg.size() - at);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return "";
      at += (size_t)n;
    }
    const std::string want = "{\"id\":" + std::to_string(id) + ",";
    const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
      for (size_t zero; (zero = buffer.find('\0')) != std::string::npos;) {
        const std::string got = buffer.substr(0, zero);
        buffer.erase(0, zero + 1);
        if (got.compare(0, want.size(), want) == 0) return got;
      }
      const int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
      pollfd p{from, POLLIN, 0};
      if (left <= 0 || (poll(&p, 1, left) <= 0 && errno != EINTR)) return "";
      if (!p.revents) continue;
      char chunk[65536];
      const ssize_t n = read(from, chunk, sizeof chunk);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return "";
      buffer.append(chunk, (size_t)n);
    }
  }
};

// A cookie in a Storage.getCookies answer: {"name":"SAPISID","value":"...","domain":".youtube.com",...}
bool hasCookie(const std::string& json, const char* name, const char* domain) {
  const std::string key = std::string("{\"name\":\"") + name + "\"", dom = std::string("\"domain\":\"") + domain + "\"";
  for (size_t at = json.find(key); at != std::string::npos; at = json.find(key, at + 1))
    if (json.substr(at, json.find('}', at) - at).find(dom) != std::string::npos) return true;
  return false;
}

// A number out of one of the profile's databases, while the browser runs; 0 if it cannot be had. Without a lock, which could
// make the browser's own write fail; a read in the middle of a write just finds nothing.
int askProfile(const std::string& file, const char* sql, const std::string& value) {
  if (access(file.c_str(), R_OK) != 0) return 0;
  std::string uri = "file:";
  for (const char ch : file) { if (ch == '%' || ch == '?' || ch == '#') { char b[4]; snprintf(b, sizeof b, "%%%02X", ch); uri += b; } else uri += ch; }
  sqlite3* db = nullptr; sqlite3_stmt* q = nullptr;
  int n = 0;
  if (sqlite3_open_v2((uri + "?immutable=1").c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr) == SQLITE_OK && sqlite3_prepare_v2(db, sql, -1, &q, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(q, 1, value.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(q) == SQLITE_ROW) n = sqlite3_column_int(q, 0);
  }
  sqlite3_finalize(q); sqlite3_close(db);
  return n;
}
// Whether the sign-in is finished: the window has been on YouTube's home, where Google leads only then (not signed in, the
// address in between ends on an error page). The history is written every 10 s. Or the cookie file, written every 30 s, names
// both of a finished sign-in (only names are read, the values are encrypted); the second was not always seen there.
bool finished(const std::string& profile, const std::string& home, const std::string& host) {
  if (askProfile(profile + "/Default/History", "SELECT COUNT(*) FROM visits v JOIN urls u ON u.id = v.url WHERE u.url = ?1 OR substr(u.url, 1, length(?1) + 1) IN (?1 || '?', ?1 || '#')", home) > 0) return true;
  for (const char* sub : {"/Default/Cookies", "/Default/Network/Cookies"})
    if (askProfile(profile + sub, "SELECT COUNT(DISTINCT name) FROM cookies WHERE host_key = ? AND name IN ('SAPISID', 'LOGIN_INFO')", host) == 2) return true;
  return false;
}

// A pipe whose ends are out of the way of the child's 0 to 4.
bool makePipe(int (&fd)[2]) {
  int p[2];
#ifdef __APPLE__
  if (pipe(p)) return false;
#else
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, p)) return false;   // as a pipe, but writing to one that is gone sends no signal (give)
#endif
  for (int i = 0; i < 2; i++) { fd[i] = fcntl(p[i], F_DUPFD_CLOEXEC, 10); ::close(p[i]); }
  return fd[0] >= 0 && fd[1] >= 0;
}

}  // namespace

void chrome_signin_end(bool read) { (read ? g_readUpTo : g_stopUpTo) = g_started.load(); }
bool chrome_signin_reading() { return g_reading; }

bool chrome_signin(const std::string& profileDir, const std::string& startUrl, const std::function<void(const std::string&)>& progress,
                   std::string& cookiesJson, std::string& userAgent, std::string& err) {
  const int me = ++g_started;
  const auto stopped = [me] { return g_stopUpTo >= me; };
  static std::mutex one;   // one at a time: an earlier one that was given up may still be closing its browser
  std::lock_guard<std::mutex> only(one);
  g_reading = false;
  struct Done { ~Done() { g_reading = false; } } done;
  // Test hooks: BT_TEST_WEB_COOKIES=<file> takes that Storage.getCookies answer instead of the browser's, and opens none
  // unless BT_TEST_WEB_SITE=<host:port> names a page (http) to open and to expect the cookies from instead of YouTube's.
  const char *testCookies = getenv("BT_TEST_WEB_COOKIES"), *testSite = getenv("BT_TEST_WEB_SITE");
  auto useTestCookies = [&] { std::ifstream in(testCookies); cookiesJson.assign(std::istreambuf_iterator<char>(in), {}); userAgent = "Mozilla/5.0"; };
  if (testCookies && !testSite) { useTestCookies(); return true; }
  const std::string url = testSite ? std::string("http://") + testSite + "/" : startUrl;
  const std::string host = testSite ? std::string(testSite).substr(0, std::string(testSite).find(':')) : ".youtube.com";
  const std::string home = testSite ? url + "home" : "https://www.youtube.com/";
  if (stopped()) { err = "cancelled"; return false; }
  std::string name;
  const std::string browser = findBrowser(name);
  if (browser.empty()) { err = "no Chrome, Chromium, Edge, Brave or Vivaldi found (the web sign-in needs one of them" FOUND_NOTE ")"; return false; }
  std::error_code ec;
  const std::string profile = std::filesystem::absolute(profileDir, ec).string();
  std::filesystem::remove_all(profile, ec);   // always an empty profile: nothing of an earlier attempt
  std::filesystem::create_directories(profile, ec);
  chmod(profile.c_str(), 0700);
  auto removeProfile = [&] {   // it held the session too (the browser's helpers may still write for a moment after it ends)
    for (int i = 0; i < 10; i++) {
      std::filesystem::remove_all(profile, ec);
      if (!std::filesystem::exists(profile)) return;
      pauseMs(500);
    }
  };
  std::vector<std::string> common = {browser, "--user-data-dir=" + profile, "--no-first-run", "--no-default-browser-check", "--disable-sync"};
#ifndef __APPLE__
  common.push_back("--password-store=basic");   // the profile lives for minutes: no key in the person's keyring, nor a question for it
#endif

  // 1. The plain window; done when it is closed, or the browser quit.
  std::vector<std::string> args = common;
  args.insert(args.end(), {"--new-window", url});
  pid_t pid = start(args);
  if (!pid) { removeProfile(); err = "could not start " + name; return false; }
  if (progress) progress(name + " is open: sign in to your Google account there (the window closes by itself afterwards, or close it)");
  const auto until = Clock::now() + std::chrono::minutes(20);
  bool shown = false, over = false;
  // Not up when started as its own app (it ended, or there is no window for a while): once more, the plain way.
  auto opened = Clock::now();
  auto plainly = [&] {
    g_plain = true;
    if (progress) progress(name + " did not come up as its own app; starting it the plain way");
    std::filesystem::remove_all(profile, ec); std::filesystem::create_directories(profile, ec); chmod(profile.c_str(), 0700);
    opened = Clock::now();
    pid = start(args);
  };
  Clock::time_point seen{}, nextLook{};   // when the sign-in was seen to be finished
  for (int none = 0; !over && !stopped() && Clock::now() < until; pauseMs(300)) {
    if (!shown && g_alone && Clock::now() > opened + std::chrono::seconds(20) && windowsOf(pid) == 0) { stop(pid); plainly(); }
    else if (ended(pid)) {
      if (shown || !g_alone) { over = true; pid = 0; break; }
      plainly();
    }
    if (!pid) { removeProfile(); err = "could not start " + name; return false; }
    const auto now = Clock::now();
    if (g_readUpTo >= me) { over = true; break; }
    if (seen == Clock::time_point{} && now >= nextLook) {
      nextLook = now + std::chrono::seconds(1);
      if (finished(profile, home, host)) { seen = now; if (progress) progress("signed in: the window closes in 10 s"); }
    }
    if (seen != Clock::time_point{} && now >= seen + GRACE) { over = true; break; }
    if (windowsOf(pid) > 0) { shown = true; none = 0; }
    else if (shown && ++none >= 4) over = true;   // for a second: not just between two windows
  }
  if (over && !stopped()) { g_reading = true; if (progress) progress("closing " + name + " and reading the session"); }
  if (pid) stop(pid);
  if (stopped()) { removeProfile(); err = "cancelled"; return false; }
  if (!over) { removeProfile(); err = "the sign-in window was still open after 20 minutes"; return false; }

  // 2. The same profile headless, commands on its fd 3, answers on its fd 4.
  args = common;
  args.insert(args.end(), {"--headless", "--remote-debugging-pipe", "about:blank"});
  std::string version;
  for (;;) {
    int in[2] = {-1, -1}, out[2] = {-1, -1};
    if (!makePipe(in) || !makePipe(out)) { for (int f : {in[0], in[1], out[0], out[1]}) if (f >= 0) ::close(f); removeProfile(); err = "no pipe for the browser"; return false; }
#ifdef __APPLE__
    fcntl(in[1], F_SETNOSIGPIPE, 1);
#endif
    pid = start(args, in[0], out[1]);
    ::close(in[0]); ::close(out[1]);
    if (pid) {
      Devtools dt; dt.to = in[1]; dt.from = out[0];
      version = dt.call("Browser.getVersion", g_alone ? 15000 : 30000);
      if (!version.empty()) {
        const size_t ua = version.find("\"userAgent\":\"");
        if (ua != std::string::npos) userAgent = version.substr(ua + 13, version.find('"', ua + 13) - ua - 13);
        const size_t h = userAgent.find("HeadlessChrome/");   // the windowed browser's own name
        if (h != std::string::npos) userAgent.erase(h, 8);
        cookiesJson = dt.call("Storage.getCookies", 10000);
        dt.call("Browser.close", 5000);
      }
      if (!waitEnd(pid, version.empty() ? 0 : 10000)) stop(pid);
    }
    ::close(in[1]); ::close(out[0]);
    if (!version.empty() || !g_alone || stopped()) break;
    g_plain = true;   // no answer when started as its own app: the plain way
    if (progress) progress(name + " did not answer as its own app; starting it the plain way");
  }
  removeProfile();
  if (!pid) { err = "could not start " + name + " to read the session"; return false; }
  if (version.empty()) { err = name + " did not answer on its DevTools pipe"; return false; }
  if (stopped()) { cookiesJson.clear(); err = "cancelled"; return false; }
  if (!hasCookie(cookiesJson, "SAPISID", host.c_str())) { err = "the sign-in was not finished yet when the browser window closed. Please try again."; return false; }
  if (testCookies) useTestCookies();
  return true;
}
