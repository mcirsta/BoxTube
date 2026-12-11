#include "bt_http.h"
#include <curl/curl.h>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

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

Http::Http() { curl = curl_easy_init(); }   // curl_global_init: once, in bt_open
Http::~Http() { if (curl) curl_easy_cleanup((CURL*)curl); }

struct Ctx { const HttpRequest* rq; HttpResponse* rs; CURL* h; };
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
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onBody);
  curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);
  curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, onHeader);
  curl_easy_setopt(h, CURLOPT_HEADERDATA, &ctx);
  if (!caFile.empty()) curl_easy_setopt(h, CURLOPT_CAINFO, caFile.c_str());
#ifdef _WIN32
  else {
    if (caBlob.empty()) caBlob = windowsRootsPem();
    if (caBlob.empty()) { rs.err = "no trusted root certificates (Windows store empty and no ca_file)"; return false; }
    curl_blob b; b.data = (void*)caBlob.data(); b.len = caBlob.size(); b.flags = CURL_BLOB_NOCOPY;
    curl_easy_setopt(h, CURLOPT_CAINFO_BLOB, &b);
  }
#endif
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
  if (rc != CURLE_OK && !(rc == CURLE_WRITE_ERROR && rs.stoppedBySink)) {
    rs.err = errbuf[0] ? errbuf : curl_easy_strerror(rc);
    return false;
  }
  return true;
}
