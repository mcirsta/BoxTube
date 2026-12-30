// HTTPS for the core: libcurl, with mbedTLS (on Linux the system's curl).
#pragma once
#include <functional>
#include <string>
#include <vector>

struct HttpRequest {
  std::string method = "GET", url, body;
  std::vector<std::string> headers;                                  // "name: value"
  std::function<bool(const unsigned char*, size_t)> sink;            // if set, the body goes here (return false to stop)
  long timeoutSec = 60;
  // if set: asked a few times a second while the request runs, also while nothing arrives; true ends the request,
  // as a sink's false does (a player closing, a seek elsewhere: a stalled request would hold them to its timeout)
  std::function<bool()> stop;
};
struct HttpResponse {
  int status = 0;
  std::string body;
  std::vector<std::string> setCookies;                               // raw Set-Cookie values
  std::string err;                                                   // transport error ("" if a response arrived)
  bool stoppedBySink = false;
};

class Http {
 public:
  Http();
  ~Http();
  void setCaFile(const std::string& pemPath) { caFile = pemPath; }
  const std::string& getCaFile() const { return caFile; }
  // Windows, no CA file: trust the Windows store plus this PEM bundle (Mozilla's roots). Set once, before any request.
  static void setBundledRoots(const std::string& pemPath);
  static void globalInit();                                          // mbedTLS threading + curl_global_init, once per process
  bool perform(const HttpRequest& rq, HttpResponse& rs);             // false = transport error (rs.err)
  // The certificates to trust, on a curl handle of one's own: caFile, or (Windows) the store plus the bundled roots, or (Linux) the system's.
  static bool setTrust(void* curlEasy, const std::string& caFile, std::string& err);
 private:
  void* curl = nullptr;
  std::string caFile;
};
