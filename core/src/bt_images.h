// Pictures without waiting: one network thread drives every picture download through curl's multi interface, so all
// the pictures in flight share one HTTP/2 connection per site (the server says how many at once; curl opens another
// connection only past that).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class ImageFetcher {
 public:
  // done: once per job, on the network thread, unless cancelled first; data is valid during the call only.
  typedef void (*Done)(void* user, int failed, const unsigned char* data, size_t size, const char* error);
  explicit ImageFetcher(std::string caFile);
  ~ImageFetcher();   // stops the thread; jobs still running end without their callback
  // urls: tried in order until one answers 200 with a body. Returns the job's handle (never 0).
  uint64_t start(std::vector<std::string> urls, Done done, void* user);
  void cancel(uint64_t handle);   // afterwards done will not be called for it (waits if it is being called right now)
 private:
  struct Impl;
  Impl* d;
};
