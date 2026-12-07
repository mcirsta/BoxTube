// Platform services for the harness (Windows now; a POSIX implementation follows for Linux/ARM).
#pragma once
#include <string>
class Engine;
struct PlatMem { long long ws = 0, priv = 0, peakWs = 0, peakPriv = 0; };  // bytes
void plat_init();
const char* plat_arch();
double plat_now_ms();          // monotonic wall clock
double plat_cpu_ms();          // process user+kernel CPU time
double plat_random();          // OS randomness, uniform [0,1)
PlatMem plat_mem();            // working set / private (commit) bytes and their peaks
void plat_sleep_ms(double ms);
void plat_mkdirs_for(const std::string& filePath);
void plat_watchdog_arm(Engine* e, double timeoutMs);   // calls e->requestInterrupt() from another thread on timeout
void plat_watchdog_disarm();
bool plat_http_post_json(const std::string& host, const std::string& path, const std::string& body, std::string& out, std::string& err, const std::string& headers = "");  // headers: raw "k: v" CRLF lines replacing the default set
std::string plat_tznames();     // "standard name|daylight name" of the system zone in English (CLDR long names); "" if unknown
void plat_exit_now(int code);   // immediate process termination (no destructors)
void plat_reset_peaks();        // best effort: restart peak working-set tracking where the OS allows it
