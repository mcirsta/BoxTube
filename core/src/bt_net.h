// The core's network thread: every request to YouTube's API and every picture goes through curl's multi interface on
// one thread, so all requests in flight share one HTTP/2 connection per site (the server says how many at once; curl
// opens another connection only past that), and callers on any thread wait only for their own answer. Media streams
// keep their own connections (bt_fetch).
#pragma once
#include "bt_http.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class Net {
 public:
  explicit Net(std::string caFile);
  ~Net();   // stops the thread; requests still running end without their callback
  // The request as Http::perform (no sink), answered compressed where the server can. Waits for the answer.
  bool perform(const HttpRequest& rq, HttpResponse& rs);
  // A picture: urls tried in order until one answers 200 with a body. done runs once, on the network thread, unless
  // cancelled first; data is valid during the call only. Returns the request's handle (never 0).
  typedef void (*Done)(void* user, int failed, const unsigned char* data, size_t size, const char* error);
  uint64_t picture(std::vector<std::string> urls, Done done, void* user);
  void cancel(uint64_t handle);   // afterwards done is not called for it (waits if it is being called right now)
  // Opens connections now (a HEAD request to each address), so the first real requests there need no handshake.
  void preconnect(const std::vector<std::string>& urls);
 private:
  struct Job;
  struct Impl;
  uint64_t start(Job* j);
  Impl* d;
};
