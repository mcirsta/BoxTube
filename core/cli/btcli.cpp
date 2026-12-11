// btcli: resolve a video with the core and fetch part of one format. No Node, no browser.
//   btcli <videoId> [--client tv_simply|tv_samsung] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]
#include "boxtube.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static const char* arg(int argc, char** argv, const char* k, const char* d) {
  for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], k)) return argv[i + 1];
  return d;
}
static bool flag(int argc, char** argv, const char* k) { for (int i = 2; i < argc; i++) if (!strcmp(argv[i], k)) return true; return false; }
static void logLine(void*, const char* s) { fprintf(stderr, "  %s\n", s); }
static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int sink(void* u, const unsigned char* p, size_t n) { return u && fwrite(p, 1, n, (FILE*)u) != n ? 1 : 0; }

int main(int argc, char** argv) {
  if (argc < 2) { fputs("usage: btcli <videoId> | search <query> | home   [--thumb] [--client tv_simply|tv_samsung] [--pot needed|never|always] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]\n", stderr); return 2; }
  const std::string root = arg(argc, argv, "--root", "."), data = arg(argc, argv, "--data", "build/btdata");
  bt_config cfg{};
  cfg.root_dir = root.c_str(); cfg.data_dir = data.c_str(); cfg.ca_file = arg(argc, argv, "--ca", nullptr);
  cfg.log = flag(argc, argv, "--quiet") ? nullptr : logLine;
  const char* pm = arg(argc, argv, "--pot", "needed");   // needed | never | always
  cfg.pot_mode = !strcmp(pm, "never") ? 1 : !strcmp(pm, "always") ? 2 : 0;
  bt_core* core = bt_open(&cfg);
  if (!core) { fputs("cannot open the core\n", stderr); return 1; }

  double t0 = nowMs();
  if (!strcmp(argv[1], "search") || !strcmp(argv[1], "home")) {   // video lists; --thumb also fetches the first picture
    bt_list* l = nullptr;
    const bool search = !strcmp(argv[1], "search");
    if (search && argc < 3) { fputs("search needs a query\n", stderr); bt_close(core); return 2; }
    if (search ? bt_search(core, argv[2], &l) : bt_home(core, &l)) { fprintf(stderr, "list failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    printf("%d videos in %.0f ms\n", bt_list_count(l), nowMs() - t0);
    for (int i = 0; i < bt_list_count(l); i++) {
      const bt_item* it = bt_list_item(l, i);
      printf("%s  %-8s %-14s %-16s %s | %s\n", it->id, it->live == 1 ? "LIVE" : it->live == 2 ? "upcoming" : it->duration, it->views, it->published, it->title, it->channel);
    }
    if (flag(argc, argv, "--thumb") && bt_list_count(l) > 0) {
      unsigned char* data = nullptr; size_t size = 0; const double t1 = nowMs();
      if (bt_image(core, bt_list_item(l, 0)->thumbnail, &data, &size)) printf("thumbnail failed: %s\n", bt_last_error(core));
      else printf("thumbnail %s: %zu bytes in %.0f ms, starts %02x %02x %02x %02x\n", bt_list_item(l, 0)->thumbnail, size, nowMs() - t1, data[0], data[1], data[2], data[3]);
      bt_free(data);
    }
    bt_list_free(l); bt_close(core);
    return 0;
  }
  bt_video* v = nullptr;
  if (bt_resolve(core, argv[1], arg(argc, argv, "--client", nullptr), &v)) { fprintf(stderr, "resolve failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
  double tResolve = nowMs() - t0;
  printf("title    %s\nauthor   %s\nlength   %s s\nclient   %s\nplayer   %s (%s; page names %s), sts %s\nresolve  %.0f ms\npot      %s (integrity token %s bytes)\n", bt_video_field(v, "title"), bt_video_field(v, "author"), bt_video_field(v, "length_seconds"),
         bt_video_field(v, "client"), bt_video_field(v, "player_used"), bt_video_field(v, "player_source"), bt_video_field(v, "player"), bt_video_field(v, "sts"), tResolve, bt_video_field(v, "pot"), bt_video_field(v, "pot_integrity_bytes"));
  const int n = bt_video_format_count(v), wantItag = atoi(arg(argc, argv, "--itag", "0"));
  const bt_format* pick = nullptr;
  printf("formats  %d\n", n);
  for (int i = 0; i < n; i++) {
    const bt_format* f = bt_video_format(v, i);
    printf("  %4d  %-11s %-16s %-8s %9lld bps %11lld bytes\n", f->itag, f->mime, f->codecs, f->height ? f->quality : "audio", f->bitrate, f->content_length);
    if (wantItag ? f->itag == wantItag : (!strncmp(f->codecs, "avc1", 4) && f->height <= 720 && f->content_length > 0 && (!pick || f->content_length > pick->content_length))) pick = f;
  }
  const double mb = atof(arg(argc, argv, "--mb", "0"));
  int rc = 0;
  if (mb > 0) {
    if (!pick) { fputs("no format to fetch\n", stderr); rc = 1; }
    else {
      const char* outPath = arg(argc, argv, "--out", nullptr);
      FILE* out = outPath ? fopen(outPath, "wb") : nullptr;
      if (outPath && !out) { fprintf(stderr, "cannot write %s\n", outPath); rc = 1; }
      long long want = (long long)(mb * 1048576.0), off = 0, total = 0; int status = 0;
      if (pick->content_length > 0 && want > pick->content_length) want = pick->content_length;
      double t1 = nowMs();
      while (!rc && off < want) {   // 1 MiB range requests, as the harness did
        long long len = want - off < 1048576 ? want - off : 1048576, got = 0;
        if (bt_fetch(core, v, pick, off, len, sink, out, &got, &status)) { fprintf(stderr, "fetch failed at %lld: %s\n", off, bt_last_error(core)); rc = 1; }
        total += got; off += len;
        if (got < len) break;
      }
      if (out) fclose(out);
      printf("fetch    itag %d: %lld bytes, HTTP %d, %.0f ms, first request %.0f ms after resolve%s%s\n", pick->itag, total, status, nowMs() - t1, t1 - t0 - tResolve, outPath ? ", saved to " : "", outPath ? outPath : "");
      if (total < want) rc = 1;
    }
  }
  bt_video_free(v);
  bt_close(core);
  return rc;
}
