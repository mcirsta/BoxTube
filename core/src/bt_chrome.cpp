// Web sign-in through the person's own Chromium browser (bt_chrome.h): Chrome, Edge, Brave or Vivaldi. It is started with an empty profile of its own and
// --remote-debugging-pipe: the DevTools protocol runs over two anonymous pipes handed to Chrome as its file
// descriptors 3 and 4 (the C runtime's handle table in STARTUPINFO.lpReserved2, as Node passes stdio), so nothing
// listens on a network port. The person signs in on Google's own page in a plain window (nothing attached: Google
// refuses a driven browser) and closes it; the profile is then opened headless and its cookies read (Storage.getCookies). This is the Windows one.
#include "bt_chrome.h"
#include <chrono>
#include <cstring>
#include <filesystem>
#include <thread>
#ifdef _WIN32
#include <windows.h>

namespace {

std::wstring widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}

// Chromium browsers (they all take --remote-debugging-pipe): the default one if it is among them, else the first
// installed; Edge comes with Windows. Firefox would need a network port instead of the pipe.
struct Browser { const wchar_t* exe; const wchar_t* progId; const wchar_t* dir; const char* name; };
const Browser BROWSERS[] = {
  {L"chrome.exe", L"ChromeHTML", L"Google\\Chrome\\Application", "Chrome"},
  {L"msedge.exe", L"MSEdgeHTM", L"Microsoft\\Edge\\Application", "Edge"},
  {L"brave.exe", L"BraveHTML", L"BraveSoftware\\Brave-Browser\\Application", "Brave"},
  {L"vivaldi.exe", L"VivaldiHTM", L"Vivaldi\\Application", "Vivaldi"},
};

std::wstring installed(const Browser& b) {
  for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {   // where the installers register it
    wchar_t buf[MAX_PATH * 2]; DWORD size = sizeof(buf);
    const std::wstring key = std::wstring(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + b.exe;
    if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS && GetFileAttributesW(buf) != INVALID_FILE_ATTRIBUTES) return buf;
  }
  for (const char* env : {"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"}) {
    const char* base = getenv(env);
    if (!base) continue;
    const std::wstring p = widen(base) + L"\\" + b.dir + L"\\" + b.exe;
    if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
  }
  return std::wstring();
}

std::wstring findBrowser(std::string& name) {
  wchar_t prog[128]; DWORD size = sizeof(prog);
  const bool hasDefault = RegGetValueW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice",
                                       L"ProgId", RRF_RT_REG_SZ, nullptr, prog, &size) == ERROR_SUCCESS;
  if (hasDefault)
    for (const Browser& b : BROWSERS)
      if (wcsncmp(prog, b.progId, wcslen(b.progId)) == 0) { std::wstring p = installed(b); if (!p.empty()) { name = b.name; return p; } }
  for (const Browser& b : BROWSERS) { std::wstring p = installed(b); if (!p.empty()) { name = b.name; return p; } }
  return std::wstring();
}

struct Devtools {
  HANDLE process = nullptr, toChrome = nullptr, fromChrome = nullptr;
  std::string buffer;
  int nextId = 1;

  bool alive() const { return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT; }
  bool send(const std::string& method, const std::string& params, int& id) {
    id = nextId++;
    std::string msg = "{\"id\":" + std::to_string(id) + ",\"method\":\"" + method + "\",\"params\":" + (params.empty() ? "{}" : params) + "}";
    msg.push_back('\0');
    DWORD written = 0;
    return WriteFile(toChrome, msg.data(), (DWORD)msg.size(), &written, nullptr) && written == msg.size();
  }
  // The answer to one command (events in between are skipped); "" when Chrome is gone or after timeoutMs.
  std::string call(const std::string& method, const std::string& params = "", int timeoutMs = 10000) {
    int id;
    if (!send(method, params, id)) return std::string();
    const std::string want = "{\"id\":" + std::to_string(id) + ",";
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
      size_t zero;
      while ((zero = buffer.find('\0')) != std::string::npos) {
        std::string msg = buffer.substr(0, zero);
        buffer.erase(0, zero + 1);
        if (msg.compare(0, want.size(), want) == 0) return msg;
      }
      DWORD avail = 0;
      if (!PeekNamedPipe(fromChrome, nullptr, 0, nullptr, &avail, nullptr)) return std::string();   // Chrome closed its end
      if (avail) {
        std::string chunk(avail, '\0'); DWORD got = 0;
        if (!ReadFile(fromChrome, &chunk[0], avail, &got, nullptr)) return std::string();
        buffer.append(chunk.data(), got);
        continue;
      }
      if (std::chrono::steady_clock::now() > end) return std::string();
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
  }
  void close() {
    if (toChrome) { CloseHandle(toChrome); toChrome = nullptr; }
    if (fromChrome) { CloseHandle(fromChrome); fromChrome = nullptr; }
    if (process) { CloseHandle(process); process = nullptr; }
  }
};

// A cookie in a Storage.getCookies answer: {"name":"SAPISID","value":"...","domain":".youtube.com",...}
bool hasCookie(const std::string& json, const char* name, const char* domain) {
  const std::string key = std::string("{\"name\":\"") + name + "\"";
  for (size_t at = json.find(key); at != std::string::npos; at = json.find(key, at + 1)) {
    const size_t end = json.find('}', at);
    if (json.substr(at, end - at).find(std::string("\"domain\":\"") + domain + "\"") != std::string::npos) return true;
  }
  return false;
}

}  // namespace

bool chrome_signin(const std::string& profileDir, const std::string& startUrl, const std::function<void(const std::string&)>& progress,
                   std::string& cookiesJson, std::string& userAgent, std::string& err) {
  std::string browserName;
  const std::wstring chrome = findBrowser(browserName);
  if (chrome.empty()) { err = "no Chrome, Edge, Brave or Vivaldi found (the web sign-in needs one of them)"; return false; }
  std::error_code ec;
  // Absolute, or Chrome takes it for another profile path and hands the window to a Chrome that is already running.
  const std::string profile = std::filesystem::absolute(std::filesystem::u8path(profileDir), ec).make_preferred().u8string();
  std::filesystem::remove_all(widen(profile), ec);   // always an empty profile: nothing of an earlier attempt
  std::filesystem::create_directories(widen(profile), ec);

  auto removeProfile = [&] {   // it held the session too (Chrome may still hold files a moment after it exits)
    for (int i = 0; i < 10; i++) {
      std::filesystem::remove_all(widen(profile), ec);
      if (!std::filesystem::exists(widen(profile))) return;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
  };

  // 1. A plain browser window, nothing attached: Google refuses to sign in to a browser driven over DevTools ("This
  //    browser or app may not be secure", 2026-12-13). The person signs in and closes the window.
  {
    std::wstring cmd = L"\"" + chrome + L"\" --user-data-dir=\"" + widen(profile) + L"\" --no-first-run --no-default-browser-check --disable-sync"
                       L" --new-window \"" + widen(startUrl) + L"\"";
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { err = "could not start " + browserName; return false; }
    CloseHandle(pi.hThread);
    if (progress) progress(browserName + " is open: sign in to your Google account there, then close that window");
    if (WaitForSingleObject(pi.hProcess, 20 * 60 * 1000) != WAIT_OBJECT_0) {
      TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hProcess); removeProfile();
      err = "the sign-in window was still open after 20 minutes"; return false;
    }
    CloseHandle(pi.hProcess);
  }

  // 2. The same profile again, headless, with the DevTools protocol on two pipes: Chrome reads commands from fd 3 and
  //    writes answers to fd 4. Its cookies are read and it is closed.
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE childRead, ourWrite, ourRead, childWrite;
  if (!CreatePipe(&childRead, &ourWrite, &sa, 0)) { removeProfile(); err = "CreatePipe failed"; return false; }
  if (!CreatePipe(&ourRead, &childWrite, &sa, 0)) { CloseHandle(childRead); CloseHandle(ourWrite); removeProfile(); err = "CreatePipe failed"; return false; }
  SetHandleInformation(ourWrite, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(ourRead, HANDLE_FLAG_INHERIT, 0);
  // The C runtime's inherited handle table: int count, count flag bytes, count handles (unaligned).
  const int count = 5;
  std::string table(sizeof(int) + count * (1 + sizeof(HANDLE)), '\0');
  memcpy(&table[0], &count, sizeof(int));
  unsigned char* flags = (unsigned char*)&table[sizeof(int)];
  HANDLE handles[count] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, childRead, childWrite};
  flags[3] = flags[4] = 0x01 | 0x08;   // FOPEN | FPIPE
  memcpy(&table[sizeof(int) + count], handles, sizeof(handles));
  std::wstring cmd = L"\"" + chrome + L"\" --user-data-dir=\"" + widen(profile) + L"\" --headless --remote-debugging-pipe --no-first-run"
                     L" --no-default-browser-check --disable-sync about:blank";
  STARTUPINFOW si{}; si.cb = sizeof(si);
  si.cbReserved2 = (WORD)table.size(); si.lpReserved2 = (LPBYTE)&table[0];
  PROCESS_INFORMATION pi{};
  const BOOL started = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
  CloseHandle(childRead); CloseHandle(childWrite);
  if (!started) { CloseHandle(ourWrite); CloseHandle(ourRead); removeProfile(); err = "could not start " + browserName + " to read the session"; return false; }
  CloseHandle(pi.hThread);
  Devtools dt; dt.process = pi.hProcess; dt.toChrome = ourWrite; dt.fromChrome = ourRead;
  const std::string version = dt.call("Browser.getVersion", "", 30000);
  if (!version.empty()) {
    const size_t ua = version.find("\"userAgent\":\"");
    if (ua != std::string::npos) userAgent = version.substr(ua + 13, version.find('"', ua + 13) - ua - 13);
    const size_t h = userAgent.find("HeadlessChrome/");   // the windowed browser's own name
    if (h != std::string::npos) userAgent.erase(h, 8);
    cookiesJson = dt.call("Storage.getCookies");
    dt.call("Browser.close", "", 5000);
  }
  if (WaitForSingleObject(dt.process, 10000) != WAIT_OBJECT_0) TerminateProcess(dt.process, 1);
  dt.close();
  removeProfile();
  if (version.empty()) { err = browserName + " did not answer on its DevTools pipe"; return false; }
  if (!hasCookie(cookiesJson, "SAPISID", ".youtube.com")) { err = "no YouTube session in the browser: the window was closed before the sign-in finished"; return false; }
  return true;
}

#elif !defined(__APPLE__)   // macOS: bt_chrome_mac.cpp
bool chrome_signin(const std::string&, const std::string&, const std::function<void(const std::string&)>&, std::string&, std::string&, std::string& err) {
  err = "the web sign-in is only on Windows and macOS so far";
  return false;
}
#endif
