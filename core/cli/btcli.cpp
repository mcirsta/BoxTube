// btcli: resolve a video with the core and fetch part of one format. No Node, no browser.
//   btcli <videoId> [--client tv_simply|tv_samsung] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]
#include "boxtube.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static const char* arg(int argc, char** argv, const char* k, const char* d) {
  for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], k)) return argv[i + 1];
  return d;
}
static bool flag(int argc, char** argv, const char* k) { for (int i = 2; i < argc; i++) if (!strcmp(argv[i], k)) return true; return false; }
static void logLine(void*, const char* s) { fprintf(stderr, "  %s\n", s); }
static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int sink(void* u, const unsigned char* p, size_t n) { return u && fwrite(p, 1, n, (FILE*)u) != n ? 1 : 0; }

int main(int argc, char** argv) {
  if (argc < 2) { fputs("usage: btcli <videoId> | search <query> | home | watch <videoId>   [--tv] [--pages N] [--chip N] [--thumb] [--client tv_simply|tv_samsung] [--pot needed|never|always] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]\n", stderr); return 2; }
  const std::string root = arg(argc, argv, "--root", "."), data = arg(argc, argv, "--data", "build/btdata");
  bt_config cfg{};
  cfg.root_dir = root.c_str(); cfg.data_dir = data.c_str(); cfg.ca_file = arg(argc, argv, "--ca", nullptr);
  cfg.log = flag(argc, argv, "--quiet") ? nullptr : logLine;
  const char* pm = arg(argc, argv, "--pot", "needed");   // needed | never | always
  cfg.pot_mode = !strcmp(pm, "never") ? 1 : !strcmp(pm, "always") ? 2 : 0;
  cfg.lists = flag(argc, argv, "--tv") ? 1 : 0;
  bt_core* core = bt_open(&cfg);
  if (!core) { fputs("cannot open the core\n", stderr); return 1; }

  double t0 = nowMs();
  if (!strcmp(argv[1], "search") || !strcmp(argv[1], "home") || !strcmp(argv[1], "watch") || !strcmp(argv[1], "channel")) {
    // Lists (web client; --tv for tv_simply), --pages N follows next pages, --thumb fetches the first picture.
    auto show = [](const bt_list* l) {
      for (int i = 0; i < bt_list_count(l); i++) {
        const bt_item* it = bt_list_item(l, i);
        if (bt_list_shelf_count(l) && (i == 0 || bt_list_item(l, i - 1)->shelf != it->shelf)) { const char* k = ""; const char* t = bt_list_shelf(l, it->shelf, &k); printf("-- %s (%s)\n", t, k); }
        printf("%s  %-8s %-12s %-14s %s | %s%s\n", it->id, it->live == 1 ? "LIVE" : it->live == 2 ? "upcoming" : it->duration, it->views, it->published, it->title, it->channel,
               *it->channel_avatar ? "" : " (no avatar)");
      }
      if (*bt_list_message(l)) printf("message: %s\n", bt_list_message(l));
      if (bt_list_chip_count(l)) {
        printf("chips:");
        for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; const char* t = bt_list_chip(l, i, &sel); printf(" %d:%s%s", i, t, sel ? "*" : ""); }
        printf("\n");
      }
    };
    const bool watch = !strcmp(argv[1], "watch") || !strcmp(argv[1], "channel"), channel = !strcmp(argv[1], "channel"), search = !strcmp(argv[1], "search");
    if ((search || watch) && argc < 3) { fputs("search needs a query, watch a video id\n", stderr); bt_close(core); return 2; }
    bt_list* own = nullptr; bt_page* page = nullptr; const bt_list* l = nullptr;
    if (watch) {
      if (channel ? bt_channel(core, argv[2], &page) : bt_watch(core, argv[2], &page)) { fprintf(stderr, "page failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
      const int tab = atoi(arg(argc, argv, "--tab", "-1"));
      if (channel && tab >= 0) {   // --tab N: open that tab of the channel instead
        bt_page* p2 = nullptr;
        if (bt_channel_tab(core, page, tab, &p2)) { fprintf(stderr, "tab failed: %s\n", bt_last_error(core)); bt_page_free(page); bt_close(core); return 1; }
        bt_page_free(page); page = p2;
      }
      printf("page in %.0f ms\n", nowMs() - t0);
      for (const char* k : {"title", "views", "short_views", "date", "relative_date", "likes", "channel", "channel_id", "handle", "avatar", "banner", "subscribers", "video_count", "verified"})
        if (*bt_page_field(page, k)) printf("  %-13s %.150s\n", k, bt_page_field(page, k));
      for (int i = 0; i < bt_page_tab_count(page); i++) { int sel = 0; const char* t = bt_page_tab(page, i, &sel); printf("  tab %d: %s%s\n", i, t, sel ? " *" : ""); }
      const std::string d = bt_page_field(page, "description");
      printf("  description   %zu characters: %.160s...\n", d.size(), d.c_str());
      l = bt_page_related(page);
      printf("related: %d videos\n", bt_list_count(l));
    } else {
      if (search ? bt_search(core, argv[2], &own) : bt_home(core, &own)) { fprintf(stderr, "list failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
      l = own;
      printf("%d videos in %.0f ms\n", bt_list_count(l), nowMs() - t0);
      const int chip = atoi(arg(argc, argv, "--chip", "-1"));
      if (chip >= 0) {   // --chip N: open that topic chip of the home page instead
        bt_list* c2 = nullptr; const double t1 = nowMs();
        if (bt_list_chip_open(core, own, chip, &c2)) { fprintf(stderr, "chip failed: %s\n", bt_last_error(core)); bt_list_free(own); bt_close(core); return 1; }
        printf("chip %d: %d videos in %.0f ms\n", chip, bt_list_count(c2), nowMs() - t1);
        bt_list_free(own); own = c2; l = own;
      }
    }
    show(l);
    const bt_item* first = bt_list_count(l) > 0 ? bt_list_item(l, 0) : nullptr;
    if (flag(argc, argv, "--thumb") && first) {
      for (const char* u : {first->thumbnail, first->channel_avatar}) {
        if (!*u) continue;
        unsigned char* data = nullptr; size_t size = 0; const double t1 = nowMs();
        if (bt_image(core, u, &data, &size)) printf("picture failed: %s\n", bt_last_error(core));
        else printf("picture %.90s: %zu bytes in %.0f ms\n", u, size, nowMs() - t1);
        bt_free(data);
      }
    }
    std::vector<bt_list*> pages;
    for (int n = atoi(arg(argc, argv, "--pages", "0")); n > 0 && bt_list_has_more(l); n--) {
      bt_list* next = nullptr; const double t1 = nowMs();
      if (bt_list_more(core, l, &next)) { printf("next page failed: %s\n", bt_last_error(core)); break; }
      printf("next page: %d videos in %.0f ms\n", bt_list_count(next), nowMs() - t1);
      show(next);
      pages.push_back(next); l = next;
    }
    for (bt_list* p : pages) bt_list_free(p);
    bt_list_free(own); bt_page_free(page); bt_close(core);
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
