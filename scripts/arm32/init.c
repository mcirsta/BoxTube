// PID 1 of the measurement guest (static, ARMv7). Mounts /proc, runs every line of /bt/jobs.txt as a command
// (words separated by spaces; a line "env K=V" sets a variable for the following commands; "# ..." is echoed),
// prints the kernel's memory view before and after, then powers the machine off.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
static void meminfo(const char* tag) {
  FILE* f = fopen("/proc/meminfo", "r"); char l[256]; printf("@@mem %s", tag);
  while (f && fgets(l, sizeof l, f)) if (!strncmp(l, "MemTotal", 8) || !strncmp(l, "MemFree", 7) || !strncmp(l, "MemAvailable", 12)) { l[strcspn(l, "\n")] = 0; char* p = strchr(l, ':'); printf(" %.*s=%ld", (int)(p - l), l, atol(p + 1)); }
  if (f) fclose(f); printf("\n"); fflush(stdout);
}
int main(void) {
  mount("proc", "/proc", "proc", 0, 0); mount("devtmpfs", "/dev", "devtmpfs", 0, 0); mount("tmpfs", "/tmp", "tmpfs", 0, "size=64m");
  setvbuf(stdout, 0, _IOLBF, 0); printf("@@boot\n"); meminfo("start");
  FILE* j = fopen("/bt/jobs.txt", "r"); char line[4096];
  if (chdir("/bt") != 0) printf("@@error no /bt\n");
  while (j && fgets(line, sizeof line, j)) {
    line[strcspn(line, "\r\n")] = 0; if (!line[0]) continue;
    if (line[0] == '#') { printf("@@%s\n", line); continue; }
    if (!strncmp(line, "env ", 4)) { putenv(strdup(line + 4)); continue; }
    char* argv[64]; int n = 0; for (char* t = strtok(line, " "); t && n < 63; t = strtok(0, " ")) argv[n++] = t; argv[n] = 0;
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    pid_t p = fork(); if (p == 0) { execv(argv[0], argv); printf("@@error exec %s\n", argv[0]); _exit(127); }
    int st = 0; struct rusage ru; wait4(p, &st, 0, &ru); clock_gettime(CLOCK_MONOTONIC, &b);
    printf("@@done rc=%d sig=%d wall_ms=%.1f user_ms=%.1f sys_ms=%.1f maxrss_kb=%ld\n", WIFEXITED(st) ? WEXITSTATUS(st) : -1, WIFSIGNALED(st) ? WTERMSIG(st) : 0,
      (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6, ru.ru_utime.tv_sec * 1e3 + ru.ru_utime.tv_usec / 1e3, ru.ru_stime.tv_sec * 1e3 + ru.ru_stime.tv_usec / 1e3, ru.ru_maxrss);
    meminfo("after");
  }
  printf("@@poweroff\n"); fflush(stdout); sync(); reboot(RB_POWER_OFF); for (;;) pause();
}
