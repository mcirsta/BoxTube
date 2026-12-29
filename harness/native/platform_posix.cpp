// POSIX (Linux, macOS) platform layer of the harness; counterpart of platform_win.cpp. Built for x86-64 Linux and for
// 32-bit ARM Linux (musl, static) by scripts/arm32/build.sh, and into the core on macOS (core/CMakeLists.txt).
//
// HTTPS: a static ARM binary under an emulator has no TLS stack, so the one request the harness makes itself
// (att/log, jnn) is handed to the host through files: with BT_HTTP_RELAY=<dir> the request is written to
// <dir>/req-<n>.json and the answer awaited in <dir>/res-<n>.txt (scripts/arm32/http-relay.mjs serves the
// directory). No sockets, no listening port. Without the variable the call fails. BT_HTTP_REPLAY=<dir> answers
// from files the relay recorded (replay-<n>.txt) instead, for runs without any network.
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include "platform.h"
#include "engine.h"
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#endif

void harness_hang_abort();
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond = PTHREAD_COND_INITIALIZER;
static Engine* g_wdEngine; static double g_wdTimeout; static unsigned g_wdGen; static bool g_wdArmed;

#ifdef __APPLE__
static const clockid_t WAIT_CLOCK = CLOCK_REALTIME;   // the only clock pthread_cond_timedwait knows there
#else
static const clockid_t WAIT_CLOCK = CLOCK_MONOTONIC;
#endif
static void deadline(timespec& ts, double ms) {
  clock_gettime(WAIT_CLOCK, &ts);
  long long ns = (long long)ts.tv_nsec + (long long)(ms * 1e6);
  ts.tv_sec += (time_t)(ns / 1000000000LL); ts.tv_nsec = (long)(ns % 1000000000LL);
}
static void* watchdog(void*) {
  pthread_mutex_lock(&g_lock);
  for (;;) {
    while (!g_wdArmed) pthread_cond_wait(&g_cond, &g_lock);
    unsigned gen = g_wdGen; timespec ts; deadline(ts, g_wdTimeout); int rc = 0;
    while (g_wdArmed && g_wdGen == gen && rc != ETIMEDOUT) rc = pthread_cond_timedwait(&g_cond, &g_lock, &ts);
    if (!(g_wdArmed && g_wdGen == gen)) continue;
    if (g_wdEngine) g_wdEngine->requestInterrupt();
    // Grace period: if JS is still running, the engine could not be interrupted; kill the process.
    deadline(ts, 4000); rc = 0;
    while (g_wdArmed && g_wdGen == gen && rc != ETIMEDOUT) rc = pthread_cond_timedwait(&g_cond, &g_lock, &ts);
    if (g_wdArmed && g_wdGen == gen) { pthread_mutex_unlock(&g_lock); harness_hang_abort(); pthread_mutex_lock(&g_lock); g_wdArmed = false; }
  }
  return nullptr;
}
void plat_init() {
#ifndef __APPLE__
  pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, WAIT_CLOCK); pthread_cond_init(&g_cond, &ca);
#endif
  pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 256 * 1024);
  pthread_create(&t, &a, watchdog, nullptr); pthread_detach(t);
}
void plat_watchdog_arm(Engine* e, double timeoutMs) {
  pthread_mutex_lock(&g_lock); g_wdEngine = e; g_wdTimeout = timeoutMs; g_wdGen++; g_wdArmed = true; pthread_cond_broadcast(&g_cond); pthread_mutex_unlock(&g_lock);
}
void plat_watchdog_disarm() {
  pthread_mutex_lock(&g_lock); g_wdEngine = nullptr; g_wdArmed = false; g_wdGen++; pthread_cond_broadcast(&g_cond); pthread_mutex_unlock(&g_lock);
}
const char* plat_arch() {
#if defined(__APPLE__) && defined(__aarch64__)
  return "macos-arm64";
#elif defined(__APPLE__)
  return "macos-x64";
#elif defined(__arm__)
  return "linux-armv7";
#elif defined(__aarch64__)
  return "linux-arm64";
#elif defined(__i386__)
  return "linux-i686";
#else
  return "linux-x64";
#endif
}
double plat_now_ms() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
double plat_cpu_ms() { timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
double plat_random() {
  unsigned int v = 0; int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) { if (read(fd, &v, sizeof v) != (ssize_t)sizeof v) v = (unsigned)rand(); close(fd); } else v = (unsigned)rand();
  return (double)v / 4294967296.0;
}
#ifdef __APPLE__
PlatMem plat_mem() {   // priv: the physical footprint, the figure Activity Monitor shows
  static long long peakPriv = 0; PlatMem m; task_vm_info_data_t i{}; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &n) != KERN_SUCCESS) return m;
  m.ws = (long long)i.resident_size; m.peakWs = (long long)i.resident_size_peak; m.priv = (long long)i.phys_footprint;
  if (m.priv > peakPriv) peakPriv = m.priv;
  m.peakPriv = peakPriv;
  return m;
}
#else
// ws = resident set, priv = anonymous resident memory plus swap (the closest thing to Windows' private bytes that
// is actually backed by RAM); peaks from the kernel (VmHWM) and, for priv, the largest value this function saw.
// Under qemu-user /proc/self describes the emulator, not the guest; use the system guest for memory figures.
PlatMem plat_mem() {
  static long long peakPriv = 0; PlatMem m; std::ifstream f("/proc/self/status"); std::string line; long long anon = -1, swap = 0, data = 0;
  while (std::getline(f, line)) {
    long long kb = 0; const char* s = line.c_str();
    if (sscanf(s, "VmRSS: %lld", &kb) == 1) m.ws = kb * 1024;
    else if (sscanf(s, "VmHWM: %lld", &kb) == 1) m.peakWs = kb * 1024;
    else if (sscanf(s, "RssAnon: %lld", &kb) == 1) anon = kb * 1024;
    else if (sscanf(s, "VmSwap: %lld", &kb) == 1) swap = kb * 1024;
    else if (sscanf(s, "VmData: %lld", &kb) == 1) data = kb * 1024;
  }
  m.priv = anon >= 0 ? anon + swap : data;
  if (m.priv > peakPriv) peakPriv = m.priv;
  m.peakPriv = peakPriv;
  return m;
}
#endif
void plat_sleep_ms(double ms) { if (ms < 1) ms = 1; timespec ts; ts.tv_sec = (time_t)(ms / 1000); ts.tv_nsec = (long)((ms - ts.tv_sec * 1000.0) * 1e6); nanosleep(&ts, nullptr); }
void plat_mkdirs_for(const std::string& filePath) {
  for (size_t i = 1; i < filePath.size(); i++)
    if (filePath[i] == '/') mkdir(filePath.substr(0, i).c_str(), 0777);
}
bool plat_http_post_json(const std::string& host, const std::string& path, const std::string& body, std::string& out, std::string& err, const std::string& headers) {
  static int seq = 0;
  if (const char* rp = getenv("BT_HTTP_REPLAY")) {      // recorded answers: <dir>/replay-<n>.txt, written by the relay
    std::ifstream f(std::string(rp) + "/replay-" + std::to_string(++seq) + ".txt", std::ios::binary);
    if (!f.good()) { err = "no recorded answer"; return false; }
    std::stringstream ss; ss << f.rdbuf(); std::string all = ss.str(); size_t nl = all.find('\n');
    out = nl == std::string::npos ? "" : all.substr(nl + 1);
    if (atoi(all.c_str()) != 200) { err = "HTTP " + std::to_string(atoi(all.c_str())); return false; }
    return true;
  }
  const char* dir = getenv("BT_HTTP_RELAY");
  if (!dir || !*dir) { err = "no HTTPS on this platform (set BT_HTTP_RELAY to a directory served by scripts/arm32/http-relay.mjs)"; return false; }
  char name[64]; snprintf(name, sizeof name, "%d-%d", (int)getpid(), ++seq);
  std::string base = std::string(dir) + "/", req = base + "req-" + name + ".json", res = base + "res-" + name + ".txt";
  { // line 1 host, line 2 path, line 3 header byte count, then the headers, then the body
    std::ofstream f(req + ".tmp", std::ios::binary);
    f << host << "\n" << path << "\n" << headers.size() << "\n" << headers << body;
    if (!f.good()) { err = "cannot write " + req; return false; }
  }
  if (rename((req + ".tmp").c_str(), req.c_str()) != 0) { err = "cannot rename request file"; return false; }
  for (double t0 = plat_now_ms(); plat_now_ms() - t0 < 60000;) {
    std::ifstream f(res, std::ios::binary);
    if (f.good()) {
      std::stringstream ss; ss << f.rdbuf(); std::string all = ss.str(); size_t nl = all.find('\n');
      int status = atoi(all.c_str()); out = nl == std::string::npos ? "" : all.substr(nl + 1);
      remove(res.c_str());
      if (status != 200) { err = "HTTP " + std::to_string(status) + ": " + out.substr(0, 120); return false; }
      return true;
    }
    plat_sleep_ms(20);
  }
  err = "relay timeout"; return false;
}
// "standard|daylight" English long names of the zone. A device would ask its time-zone API; here the caller says
// (BT_TZNAMES), otherwise the shim's built-in table is used.
std::string plat_tznames() {
  const char* s = getenv("BT_TZNAMES");
  if (s) return s;
  std::string out;
#ifdef __APPLE__
  CFTimeZoneRef tz = CFTimeZoneCopySystem(); CFLocaleRef en = CFLocaleCreate(nullptr, CFSTR("en_US"));
  for (CFTimeZoneNameStyle style : {kCFTimeZoneNameStyleStandard, kCFTimeZoneNameStyleDaylightSaving}) {
    char buf[128] = ""; CFStringRef n = CFTimeZoneCopyLocalizedName(tz, style, en);
    if (n) { CFStringGetCString(n, buf, sizeof buf, kCFStringEncodingUTF8); CFRelease(n); }
    if (style == kCFTimeZoneNameStyleDaylightSaving) out += "|";
    out += buf;
  }
  CFRelease(en); CFRelease(tz);
#endif
  return out;
}
void plat_exit_now(int code) { fflush(stdout); _exit(code); }
void plat_reset_peaks() { int fd = open("/proc/self/clear_refs", O_WRONLY); if (fd >= 0) { if (write(fd, "5", 1) != 1) {} close(fd); } }
