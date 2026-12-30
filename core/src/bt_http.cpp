#include "bt_http.h"
#include <curl/curl.h>
#include <cstdio>
#include <cstring>
#include <chrono>
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#include <mbedtls/threading.h>
#endif
#include <mutex>

#ifdef _WIN32
// mbedTLS does not read the Windows certificate store: export its trusted roots as one PEM blob.
static std::string windowsRootsPem() {
  std::string pem;
  HCERTSTORE st = CertOpenSystemStoreW(0, L"ROOT");
  if (!st) return pem;
  FILETIME now; GetSystemTimeAsFileTime(&now);
  for (PCCERT_CONTEXT c = nullptr; (c = CertEnumCertificatesInStore(st, c)) != nullptr;) {
    if (CompareFileTime(&c->pCertInfo->NotAfter, &now) < 0) continue;
    DWORD n = 0;
    if (!CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, nullptr, &n)) continue;
    std::string one(n, '\0');
    if (CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, &one[0], &n)) { one.resize(n); pem += one; }
  }
  CertCloseStore(st, 0);
  return pem;
}
#endif

#ifdef _WIN32
// mbedTLS 4's crypto layer is thread-safe only with MBEDTLS_THREADING_C; without it, pictures fetched on several
// threads at once corrupted each other's handshakes ("invalid public key", "not correctly signed").
static_assert(sizeof(mbedtls_platform_mutex_t) == sizeof(SRWLOCK), "threading_alt.h layout");
static_assert(sizeof(mbedtls_platform_condition_variable_t) == sizeof(CONDITION_VARIABLE), "threading_alt.h layout");
static int mxInit(mbedtls_platform_mutex_t* m) { InitializeSRWLock((PSRWLOCK)m); return 0; }
static void mxFree(mbedtls_platform_mutex_t*) {}
static int mxLock(mbedtls_platform_mutex_t* m) { AcquireSRWLockExclusive((PSRWLOCK)m); return 0; }
static int mxUnlock(mbedtls_platform_mutex_t* m) { ReleaseSRWLockExclusive((PSRWLOCK)m); return 0; }
static int cvInit(mbedtls_platform_condition_variable_t* c) { InitializeConditionVariable((PCONDITION_VARIABLE)c); return 0; }
static void cvFree(mbedtls_platform_condition_variable_t*) {}
static int cvSignal(mbedtls_platform_condition_variable_t* c) { WakeConditionVariable((PCONDITION_VARIABLE)c); return 0; }
static int cvBroadcast(mbedtls_platform_condition_variable_t* c) { WakeAllConditionVariable((PCONDITION_VARIABLE)c); return 0; }
static int cvWait(mbedtls_platform_condition_variable_t* c, mbedtls_platform_mutex_t* m) {
  return SleepConditionVariableSRW((PCONDITION_VARIABLE)c, (PSRWLOCK)m, INFINITE, 0) ? 0 : MBEDTLS_ERR_THREADING_USAGE_ERROR;
}
#endif

void Http::globalInit() {
  static std::once_flag once;
  std::call_once(once, [] {
#ifdef _WIN32
    mbedtls_threading_set_alt(mxInit, mxFree, mxLock, mxUnlock, cvInit, cvFree, cvSignal, cvBroadcast, cvWait);
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
  });
}

static std::string g_bundledRoots;
void Http::setBundledRoots(const std::string& pemPath) { g_bundledRoots = pemPath; }

// Elsewhere than on Windows the bundled list is all: mbedTLS reads no system store.
// The Windows store holds only the roots Windows has needed so far (it fetches others on demand, which mbedTLS cannot);
// Google's own roots were missing on a test PC. So: the store plus the bundled Mozilla list, built once per process.
static const std::string& trustedRootsPem() {
  static const std::string pem = [] {
#ifdef _WIN32
    std::string p = windowsRootsPem();
#else
    std::string p;
#endif
    if (!g_bundledRoots.empty()) {
      if (FILE* f = fopen(g_bundledRoots.c_str(), "rb")) {
        char buf[65536]; size_t n; p += "\n";
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) p.append(buf, n);
        fclose(f);
      }
    }
    return p;
  }();
  return pem;
}

Http::Http() { globalInit(); curl = curl_easy_init(); }   // globalInit first: curl would otherwise start mbedTLS without its mutexes
Http::~Http() { if (curl) curl_easy_cleanup((CURL*)curl); }

struct Ctx { const HttpRequest* rq; HttpResponse* rs; CURL* h; std::chrono::steady_clock::time_point asked{}; };
// curl calls this often while data flows and about once a second while none does
static int onProgress(void* u, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  Ctx* c = (Ctx*)u;
  const auto now = std::chrono::steady_clock::now();
  if (now - c->asked < std::chrono::milliseconds(250)) return 0;
  c->asked = now;
  if (!c->rq->stop()) return 0;
  c->rs->stoppedBySink = true;
  return 1;
}
static size_t onBody(char* p, size_t sz, size_t n, void* u) {
  Ctx* c = (Ctx*)u; size_t len = sz * n;
  if (c->rq->sink) {
    long code = 0; curl_easy_getinfo(c->h, CURLINFO_RESPONSE_CODE, &code);
    if (code == 200 || code == 206) { if (!c->rq->sink((const unsigned char*)p, len)) { c->rs->stoppedBySink = true; return 0; } return len; }
  }
  if (c->rs->body.size() + len > (64u << 20)) return 0;
  c->rs->body.append(p, len); return len;
}
static size_t onHeader(char* p, size_t sz, size_t n, void* u) {
  Ctx* c = (Ctx*)u; size_t len = sz * n;
  if (len > 11 && curl_strnequal(p, "set-cookie:", 11)) {
    std::string v(p + 11, len - 11);
    while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
    size_t i = 0; while (i < v.size() && v[i] == ' ') i++;
    c->rs->setCookies.push_back(v.substr(i));
  }
  return len;
}

bool Http::setTrust(void* easy, const std::string& caFile, std::string& err) {
  CURL* h = (CURL*)easy;
  if (!caFile.empty()) curl_easy_setopt(h, CURLOPT_CAINFO, caFile.c_str());
#ifndef __linux__   // there curl knows the system's own
  else {
    const std::string& roots = trustedRootsPem();
    if (roots.empty()) { err = "no trusted root certificates (no system store, no bundle and no ca_file)"; return false; }
    curl_blob b; b.data = (void*)roots.data(); b.len = roots.size(); b.flags = CURL_BLOB_NOCOPY;
    curl_easy_setopt(h, CURLOPT_CAINFO_BLOB, &b);
  }
#else
  (void)err;
#endif
  return true;
}

bool Http::perform(const HttpRequest& rq, HttpResponse& rs) {
  CURL* h = (CURL*)curl;
  if (!h) { rs.err = "curl_easy_init failed"; return false; }
  curl_easy_reset(h);
  Ctx ctx{&rq, &rs, h};
  curl_easy_setopt(h, CURLOPT_URL, rq.url.c_str());
  curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
  curl_easy_setopt(h, CURLOPT_TIMEOUT, rq.timeoutSec);
  curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
  // HTTP/2 where the server offers it (ALPN), and answers compressed (brotli, gzip), unpacked here: YouTube's JSON
  // shrinks about twenty-fold
  curl_easy_setopt(h, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_2TLS);
  curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onBody);
  curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);
  curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, onHeader);
  curl_easy_setopt(h, CURLOPT_HEADERDATA, &ctx);
  if (rq.stop) {
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, &ctx);
  }
  if (!setTrust(h, caFile, rs.err)) return false;
  curl_slist* hl = nullptr;
  for (const std::string& x : rq.headers) hl = curl_slist_append(hl, x.c_str());
  hl = curl_slist_append(hl, "Expect:");
  curl_easy_setopt(h, CURLOPT_HTTPHEADER, hl);
  if (rq.method == "POST") {
    curl_easy_setopt(h, CURLOPT_POST, 1L);
    curl_easy_setopt(h, CURLOPT_POSTFIELDS, rq.body.data());
    curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)rq.body.size());
  }
  char errbuf[CURL_ERROR_SIZE] = {0};
  curl_easy_setopt(h, CURLOPT_ERRORBUFFER, errbuf);
  CURLcode rc = curl_easy_perform(h);
  curl_slist_free_all(hl);
  long code = 0; curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code); rs.status = (int)code;
  if (rc != CURLE_OK && !((rc == CURLE_WRITE_ERROR || rc == CURLE_ABORTED_BY_CALLBACK) && rs.stoppedBySink)) {
    rs.err = errbuf[0] ? errbuf : curl_easy_strerror(rc);
    return false;
  }
  return true;
}
