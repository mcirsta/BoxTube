#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <direct.h>
#include "platform.h"
#include "engine.h"

void harness_hang_abort();
static LARGE_INTEGER g_freq;
static HANDLE g_wdEvent, g_wdThread, g_wdArmed;
static CRITICAL_SECTION g_wdLock;
static Engine* g_wdEngine; static double g_wdTimeout;

static DWORD WINAPI watchdog(LPVOID) {
  for (;;) {
    WaitForSingleObject(g_wdArmed, INFINITE);
    EnterCriticalSection(&g_wdLock); double t = g_wdTimeout; LeaveCriticalSection(&g_wdLock);
    if (WaitForSingleObject(g_wdEvent, (DWORD)t) == WAIT_TIMEOUT) {
      EnterCriticalSection(&g_wdLock);
      if (g_wdEngine) g_wdEngine->requestInterrupt();
      LeaveCriticalSection(&g_wdLock);
      // Grace period: if JS is still running, the engine could not be interrupted. The only remedy
      // left to a host is to kill the process (this is what a helper-process design would do).
      if (WaitForSingleObject(g_wdEvent, 4000) == WAIT_TIMEOUT) harness_hang_abort();
    }
  }
}
void plat_init() {
  QueryPerformanceFrequency(&g_freq);
  InitializeCriticalSection(&g_wdLock);
  g_wdEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  g_wdArmed = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  g_wdThread = CreateThread(nullptr, 0, watchdog, nullptr, 0, nullptr);
}
void plat_watchdog_arm(Engine* e, double timeoutMs) {
  EnterCriticalSection(&g_wdLock); g_wdEngine = e; g_wdTimeout = timeoutMs; LeaveCriticalSection(&g_wdLock);
  ResetEvent(g_wdEvent); SetEvent(g_wdArmed);
}
void plat_watchdog_disarm() {
  EnterCriticalSection(&g_wdLock); g_wdEngine = nullptr; LeaveCriticalSection(&g_wdLock);
  SetEvent(g_wdEvent); Sleep(0);
}
const char* plat_arch() {
#if defined(_M_IX86) || defined(__i386__)
  return "win-i686";
#else
  return "win-x64";
#endif
}
double plat_now_ms() { LARGE_INTEGER c; if (!g_freq.QuadPart) QueryPerformanceFrequency(&g_freq); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)g_freq.QuadPart; }
double plat_cpu_ms() {
  FILETIME a, b, k, u; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
  ULARGE_INTEGER kk, uu; kk.LowPart = k.dwLowDateTime; kk.HighPart = k.dwHighDateTime; uu.LowPart = u.dwLowDateTime; uu.HighPart = u.dwHighDateTime;
  return (double)(kk.QuadPart + uu.QuadPart) / 10000.0;
}
double plat_random() { unsigned int v = 0; BCryptGenRandom(nullptr, (PUCHAR)&v, sizeof v, BCRYPT_USE_SYSTEM_PREFERRED_RNG); return (double)v / 4294967296.0; }
PlatMem plat_mem() {
  PROCESS_MEMORY_COUNTERS_EX pmc; pmc.cb = sizeof pmc; PlatMem m;
  if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof pmc)) {
    m.ws = (long long)pmc.WorkingSetSize; m.priv = (long long)pmc.PrivateUsage; m.peakWs = (long long)pmc.PeakWorkingSetSize; m.peakPriv = (long long)pmc.PeakPagefileUsage;
  }
  return m;
}
void plat_sleep_ms(double ms) { Sleep((DWORD)(ms < 1 ? 1 : ms)); }
void plat_mkdirs_for(const std::string& filePath) {
  for (size_t i = 0; i < filePath.size(); i++)
    if ((filePath[i] == '/' || filePath[i] == '\\') && i > 2) _mkdir(filePath.substr(0, i).c_str());
}
static std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }
bool plat_http_post_json(const std::string& host, const std::string& path, const std::string& body, std::string& out, std::string& err, const std::string& headers) {
  bool ok = false; HINTERNET s = nullptr, c = nullptr, r = nullptr;
  const wchar_t* UA = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/158.0.0.0 Safari/537.36";
  const wchar_t* HDR = L"content-type: application/json+protobuf\r\nx-goog-api-key: AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw\r\nx-user-agent: grpc-web-javascript/0.1\r\n";
  std::wstring hdr = headers.empty() ? std::wstring(HDR) : widen(headers);
  do {
    s = WinHttpOpen(UA, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { err = "WinHttpOpen"; break; }
    c = WinHttpConnect(s, widen(host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!c) { err = "WinHttpConnect"; break; }
    r = WinHttpOpenRequest(c, L"POST", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!r) { err = "WinHttpOpenRequest"; break; }
    if (!WinHttpSendRequest(r, hdr.c_str(), (DWORD)-1, (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) || !WinHttpReceiveResponse(r, nullptr)) { err = "send/receive failed: " + std::to_string(GetLastError()); break; }
    DWORD status = 0, sz = sizeof status;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);
    for (;;) { char buf[8192]; DWORD n = 0; if (!WinHttpReadData(r, buf, sizeof buf, &n) || !n) break; out.append(buf, n); }
    if (status != 200) { err = "HTTP " + std::to_string(status) + ": " + out.substr(0, 120); break; }
    ok = true;
  } while (0);
  if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s);
  return ok;
}
// English long names of the system time zone ("Eastern European Standard Time|Eastern European Summer Time"), the
// form Chrome prints in Date.prototype.toString. Taken from the ICU that ships with Windows (icu.dll), loaded
// dynamically so it cannot clash with an engine's own ICU. Empty when unavailable.
std::string plat_tznames() {
  HMODULE h = LoadLibraryW(L"icu.dll");
  if (!h) return "";
  typedef int32_t(__cdecl* GetDefault)(wchar_t*, int32_t, int*);
  typedef void*(__cdecl* Open)(const wchar_t*, int32_t, const char*, int, int*);
  typedef int32_t(__cdecl* GetName)(void*, int, const char*, wchar_t*, int32_t, int*);
  typedef void(__cdecl* Close)(void*);
  GetDefault getDefault = (GetDefault)GetProcAddress(h, "ucal_getDefaultTimeZone");
  Open open = (Open)GetProcAddress(h, "ucal_open");
  GetName getName = (GetName)GetProcAddress(h, "ucal_getTimeZoneDisplayName");
  Close close = (Close)GetProcAddress(h, "ucal_close");
  std::string out;
  if (getDefault && open && getName && close) {
    int ec = 0; wchar_t id[128];
    int32_t n = getDefault(id, 128, &ec);
    void* cal = ec <= 0 ? open(id, n, "en_US", 1 /*UCAL_GREGORIAN*/, &ec) : nullptr;
    if (cal && ec <= 0) {
      for (int type : {0 /*UCAL_STANDARD*/, 2 /*UCAL_DST*/}) {
        wchar_t name[128]; ec = 0;
        int32_t m = getName(cal, type, "en_US", name, 128, &ec);
        if (ec > 0 || m <= 0) { out.clear(); break; }
        if (!out.empty()) out += "|";
        for (int32_t i = 0; i < m; i++) out += (char)(name[i] < 128 ? name[i] : '?');
      }
    }
    if (cal) close(cal);
  }
  FreeLibrary(h);
  return out;
}
void plat_exit_now(int code) { TerminateProcess(GetCurrentProcess(), (UINT)code); }
void plat_reset_peaks() {}  // Windows cannot reset process peaks; peaks are therefore per process run
