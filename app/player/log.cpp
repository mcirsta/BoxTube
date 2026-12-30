#include "reader.h"
#include <cstdarg>
#include <cstdio>

void (*playerLog)(const char* line) = [](const char* line) { fprintf(stderr, "%s\n", line); };
void playerSay(const char* format, ...) {
  char b[512]; va_list a; va_start(a, format); vsnprintf(b, sizeof b, format, a); va_end(a);
  playerLog(b);
}
