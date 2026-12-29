#include "decoderfreeze.h"
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <unistd.h>
#include <algorithm>
#include <cstdarg>
#include <map>

void (*nativeLog)(const char*) = [](const char* line) { NSLog(@"%s", line); };
std::string nativeFreezeFolder;
void nativeSay(const char* format, ...) { char b[1200]; va_list a; va_start(a, format); vsnprintf(b, sizeof b, format, a); va_end(a); nativeLog(b); }

// Programs with the video part open ("pid 723, mediaanalysisd"), by process.
static std::map<int, std::string> videoUsers() {
  std::map<int, std::string> who; io_iterator_t all = 0;
  if (IORegistryCreateIterator(kIOMainPortDefault, kIOServicePlane, kIORegistryIterateRecursively, &all)) return who;
  while (io_object_t o = IOIteratorNext(all)) {
    io_name_t kind = ""; IOObjectGetClass(o, kind);
    if (strstr(kind, "VideoContext") || strstr(kind, "AVD"))   // Intel's and AMD's drivers; Apple's own chips
      if (NSString* s = CFBridgingRelease(IORegistryEntryCreateCFProperty(o, CFSTR("IOUserClientCreator"), nullptr, 0)); [s isKindOfClass:NSString.class])
        if (const int pid = [s hasPrefix:@"pid "] ? [s substringFromIndex:4].intValue : 0) who[pid] = s.UTF8String;
    IOObjectRelease(o);
  }
  IOObjectRelease(all); return who;
}
static double cpuSeconds(int pid) {   // -1: another user's process
  rusage_info_v0 r = {}; mach_timebase_info_data_t t; mach_timebase_info(&t);
  return proc_pid_rusage(pid, RUSAGE_INFO_V0, (rusage_info_t*)&r) ? -1 : double(r.ri_user_time + r.ri_system_time) * t.numer / t.denom / 1e9;
}

static void lookAround(NSString* base) {
  const auto users = videoUsers(); std::map<int, double> cpu;
  for (const auto& u : users) cpu[u.first] = cpuSeconds(u.first);
  const double t0 = CFAbsoluteTimeGetCurrent();
  std::vector<int> pids(4096); pids.resize(size_t(std::max(0, proc_listallpids(pids.data(), int(pids.size() * sizeof(int))))));
  NSMutableArray<NSTask*>* tasks = [NSMutableArray array];
  auto stacks = [&](int pid, NSString* name) {
    NSTask* t = [NSTask new]; t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/sample"];
    t.arguments = @[@(pid).stringValue, @"1", @"10", @"-mayDie", @"-file", [NSString stringWithFormat:@"%@-%@-%d.txt", base, name, pid]];   // a second, every 10 ms
    t.standardOutput = t.standardError = NSFileHandle.fileHandleWithNullDevice;
    if ([t launchAndReturnError:nil]) [tasks addObject:t]; else nativeSay("decoder: no stacks of process %d (sample does not start)", pid);
  };
  std::vector<int> decoders;   // each program has its own; those with nothing open are left out
  for (int pid : pids) { char n[64] = ""; if (proc_name(pid, n, sizeof n) > 0 && !strncmp(n, "VTDecoderXPCServ", 16) && cpuSeconds(pid) >= 0) decoders.push_back(pid); }
  const bool named = std::any_of(decoders.begin(), decoders.end(), [&](int p) { return users.count(p) > 0; });
  for (int pid : decoders) if ((!named || users.count(pid)) && tasks.count < 6) stacks(pid, @"decoder");
  stacks(getpid(), @"BoxTube");
  usleep(1000000);
  const double took = CFAbsoluteTimeGetCurrent() - t0;
  std::string line;
  for (const auto& u : users) {
    const double a = cpu[u.first], b = cpuSeconds(u.first); char n[24];
    snprintf(n, sizeof n, a < 0 || b < 0 ? " (?)" : " (%.0f%% CPU)", (b - a) / took * 100);
    line += (line.empty() ? "" : "; ") + u.second + n;
  }
  nativeSay("decoder: the graphics chip's video part is open in: %s. This is pid %d", line.empty() ? "nothing it names" : line.c_str(), getpid());
  const double until = t0 + 15;
  for (NSTask* t in tasks) { while (t.running && CFAbsoluteTimeGetCurrent() < until) usleep(50000); if (t.running) { [t terminate]; nativeSay("decoder: reading the stacks of process %s took too long", [t.arguments[0] UTF8String]); } }
  nativeSay("decoder: stacks of %lu processes are in %s-*.txt", (unsigned long)tasks.count, base.fileSystemRepresentation);
}

static void keepSamples(NSString* path, const std::string& head, CFDataRef config, const std::vector<CMBlockBufferRef>& samples) {
  FILE* o = fopen(path.fileSystemRepresentation, "wb");
  auto block = [o](const void* d, size_t n) { const uint32_t v = uint32_t(n); fwrite(&v, 4, 1, o); fwrite(d, 1, n, o); };
  if (o) { fwrite(head.data(), 1, head.size(), o); block(CFDataGetBytePtr(config), size_t(CFDataGetLength(config))); }
  for (auto b : samples) { char* d = nullptr; size_t n = 0; if (o && !CMBlockBufferGetDataPointer(b, 0, nullptr, &n, &d)) block(d, n); CFRelease(b); }
  CFRelease(config);
  if (!o) { nativeSay("decoder: its samples could not be saved"); return; }
  const bool ok = !ferror(o); fclose(o);
  nativeSay("decoder: what it was given since the last key frame is %s %s", ok ? "in" : "not complete in", path.fileSystemRepresentation);
}

// macOS restarts a graphics chip that hangs, and says so in a report of its own.
static void graphicsReport(NSString* folder, NSDate* from) {
  NSString* dir = @"/Library/Logs/DiagnosticReports"; NSFileManager* m = NSFileManager.defaultManager; bool any = false;
  for (NSString* n in [m contentsOfDirectoryAtPath:dir error:nil]) {
    NSString* p = [dir stringByAppendingPathComponent:n];
    if (![n hasSuffix:@".gpuRestart"] || [[m attributesOfItemAtPath:p error:nil].fileModificationDate compare:from] == NSOrderedAscending) continue;
    any = true;
    const bool copied = [m copyItemAtPath:p toPath:[folder stringByAppendingPathComponent:[@"decoder-gpu-" stringByAppendingString:n]] error:nil];
    nativeSay("decoder: macOS restarted a graphics chip: %s%s", p.fileSystemRepresentation, copied ? " (copied beside this log)" : "");
  }
  if (!any) nativeSay("decoder: macOS reported no graphics restart in the 30 s after the freeze");
}

static void tidy(NSString* folder) {   // decoder-<yyyyMMdd-HHmmss>…: the last three times
  NSFileManager* m = NSFileManager.defaultManager; NSMutableArray* times = [NSMutableArray array]; NSArray* files = [[m contentsOfDirectoryAtPath:folder error:nil] sortedArrayUsingSelector:@selector(compare:)];
  auto timeOf = [](NSString* n) -> NSString* { return [n hasPrefix:@"decoder-2"] && n.length > 23 ? [n substringToIndex:23] : nil; };
  for (NSString* n in files) if (NSString* t = timeOf(n); t && ![times containsObject:t]) [times addObject:t];
  for (NSString* n in files) if (NSString* t = timeOf(n); t && [times indexOfObject:t] + 3 < times.count) [m removeItemAtPath:[folder stringByAppendingPathComponent:n] error:nil];
}

void decoderFroze(const std::string& head, CFDataRef config, const std::vector<CMBlockBufferRef>& samples) {
  if (nativeFreezeFolder.empty()) return;
  NSString* folder = @(nativeFreezeFolder.c_str()); NSDate* now = NSDate.date;
  NSDateFormatter* f = [NSDateFormatter new]; f.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; f.dateFormat = @"yyyyMMdd-HHmmss";
  NSString* base = [folder stringByAppendingPathComponent:[@"decoder-" stringByAppendingString:[f stringFromDate:now]]];
  for (auto b : samples) CFRetain(b);
  CFRetain(config);
  const std::vector<CMBlockBufferRef> mine = samples; const std::string h = head;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{   // at once, while it is still stuck
    lookAround(base);
    keepSamples([base stringByAppendingString:@".frozen"], h, config, mine);
    tidy(folder);
  });
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ graphicsReport(folder, [now dateByAddingTimeInterval:-10]); });
}
