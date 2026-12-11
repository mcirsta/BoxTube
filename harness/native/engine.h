// Common engine adapter interface. One adapter is linked per harness binary (bt-<engine>.exe).
// The boundary is deliberately string-only: the shared JS driver (harness/js/driver.js) exchanges
// bulk data through the host file functions, so adapters stay thin and equivalent.
#pragma once
#include <cstdint>
#include <string>

struct EngineOptions {
  size_t heapLimitBytes = 0;   // 0 = engine default. An ENGINE heap limit, not a process limit.
  size_t stackLimitBytes = 0;  // 0 = engine default
};

struct HeapStats {
  int64_t used = -1;      // live/allocated bytes as the engine accounts them (-1 = not available)
  int64_t capacity = -1;  // heap reserved/committed by the engine (-1 = not available)
};

// Host services implemented once in main.cpp and exposed to JS by each adapter as
// __host_log(s), __host_now(), __host_random(), __host_read(path), __host_write(path, text).
void host_log(const std::string& s);
double host_now();
double host_random();
bool host_read(const std::string& path, std::string& out);
bool host_write(const std::string& path, const std::string& text);
// HTTP for scripts (core library; the harness has a stub): __host_http(method, url, "k: v\n" header lines, body) returns
// "<status>\n<set-cookie line>..." and keeps the response body for __host_http_body(). Throws on a transport error.
bool host_http(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, std::string& meta, std::string& err);
const std::string& host_http_body();

class Engine {
 public:
  virtual ~Engine() {}
  virtual const char* name() = 0;
  virtual std::string version() = 0;
  virtual bool init(const EngineOptions& opt, std::string& err) = 0;
  // Evaluates global code. On success returns true and the completion value converted to string.
  virtual bool eval(const std::string& utf8Source, const std::string& name, std::string& out, std::string& err) = 0;
  virtual void pumpJobs() = 0;                 // drain promise jobs / microtasks
  virtual void requestInterrupt() = 0;         // thread-safe: make running JS throw/terminate soon
  virtual bool supportsInterrupt() = 0;
  virtual void clearInterrupt() = 0;
  virtual HeapStats heapStats() = 0;
  virtual void collectGarbage() = 0;
  // Optional bytecode cache: compile source to a blob / run a blob. Return false if unsupported.
  virtual bool compileToCache(const std::string& utf8Source, const std::string& name, std::string& blob, std::string& err) { err = "unsupported"; return false; }
  virtual bool evalCache(const std::string& blob, const std::string& name, std::string& out, std::string& err) { err = "unsupported"; return false; }
};

Engine* createEngine();
