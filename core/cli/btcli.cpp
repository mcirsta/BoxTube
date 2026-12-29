// btcli: resolve a video with the core and fetch part of one format. No Node, no browser.
//   btcli <videoId> [--client tv_simply|tv_samsung] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]
#include "boxtube.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
static int seekTo(FILE* f, long long at, int from) { return _fseeki64(f, at, from); }
#else
static int seekTo(FILE* f, long long at, int from) { return fseeko(f, (off_t)at, from); }
#endif
static const char* arg(int argc, char** argv, const char* k, const char* d) {
  for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], k)) return argv[i + 1];
  return d;
}
static bool flag(int argc, char** argv, const char* k) { for (int i = 2; i < argc; i++) if (!strcmp(argv[i], k)) return true; return false; }
static void logLine(void*, const char* s) { fprintf(stderr, "  %s\n", s); }
static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int sink(void* u, const unsigned char* p, size_t n) { return u && fwrite(p, 1, n, (FILE*)u) != n ? 1 : 0; }

int main(int argc, char** argv) {
  if (argc < 2) { fputs("usage: btcli <videoId> | search <query> | home | watch <videoId> [--list <playlistId> [--index N]] | channel <channelId> [--tab N] | playlist <playlistId> | comments <videoId> [--replies N] | subscriptions | history | myplaylists | myplaylist <id> | state <videoId> | act <action> <id> [extra] | signin | account | signout   [--tv] [--pages N] [--chip N] [--thumb] [--client tv_simply|tv_samsung] [--pot needed|never|always] [--itag N] [--mb N] [--out file] [--root dir] [--data dir] [--ca file.pem] [--quiet]\n", stderr); return 2; }
  const std::string root = arg(argc, argv, "--root", "."), data = arg(argc, argv, "--data", "build/btdata");
  bt_config cfg{};
  cfg.root_dir = root.c_str(); cfg.data_dir = data.c_str(); cfg.ca_file = arg(argc, argv, "--ca", nullptr);
  cfg.log = flag(argc, argv, "--quiet") ? nullptr : logLine;
  const char* pm = arg(argc, argv, "--pot", "needed");   // needed | never | always
  cfg.pot_mode = !strcmp(pm, "never") ? 1 : !strcmp(pm, "always") ? 2 : 0;
  cfg.lists = flag(argc, argv, "--tv") ? 1 : 0;
  const bool forceSabr = flag(argc, argv, "--sabr");   // downloads and --stream-test over SABR
  bt_core* core = bt_open(&cfg);
  if (!core) { fputs("cannot open the core\n", stderr); return 1; }
  bt_force_sabr(core, forceSabr);

  // Account (opt-in): sign in with a code entered in the person's own browser, show it, or sign out.
  if (!strcmp(argv[1], "signin")) {
    bt_signin* s = nullptr;
    if (bt_signin_start(core, &s)) { fprintf(stderr, "sign-in failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    printf("To sign in, open %s in your browser and enter the code  %s\n", bt_signin_url(s), bt_signin_code(s));
    fflush(stdout);
    int rc;
    while ((rc = bt_signin_poll(core, s)) == 2) std::this_thread::sleep_for(std::chrono::seconds(bt_signin_interval(s)));
    if (rc) fprintf(stderr, "sign-in failed: %s\n", bt_last_error(core));
    else { const char *name = "", *handle = ""; bt_account_info(core, &name, &handle, nullptr); printf("signed in as %s %s\n", name, handle); }
    bt_signin_free(s); bt_close(core); return rc ? 1 : 0;
  }
  if (!strcmp(argv[1], "websignin")) {   // the person signs in themselves in their own browser, which BoxTube opens
    const int rc = bt_web_signin(core);
    puts(rc ? bt_last_error(core) : "signed in on the web");
    bt_close(core); return rc;
  }
  if (!strcmp(argv[1], "webrenew")) {
    const int rc = bt_web_renew(core);
    puts(rc ? bt_last_error(core) : "web session renewed");
    bt_close(core); return rc;
  }
  if (!strcmp(argv[1], "websignout")) {
    const int rc = bt_web_signout(core);
    puts(rc ? bt_last_error(core) : "web session removed");
    bt_close(core); return rc;
  }
  if (!strcmp(argv[1], "account")) {
    if (!bt_signed_in(core) && !bt_web_signed_in(core)) { puts("not signed in"); bt_close(core); return 0; }
    const char *name = "", *handle = "", *photo = "";
    if (bt_account_info(core, &name, &handle, &photo)) { fprintf(stderr, "account: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    printf("signed in as %s %s\nphoto %s\n", name, handle, photo);
    bt_close(core); return 0;
  }
  if (!strcmp(argv[1], "channels")) {   // the channels the account follows (web sign-in)
    char* text = nullptr;
    if (bt_subscribed_channels(core, &text)) { fprintf(stderr, "channels: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    int n = 0; for (const char* p = text; *p; p++) n += *p == '\n';
    printf("%d channels\n", n);
    fputs(text, stdout);
    bt_free(text); bt_close(core); return 0;
  }
  if (!strcmp(argv[1], "sponsor")) {   // sponsor <videoId> [categories, comma-separated]: its SponsorBlock stretches
    if (argc < 3) { fputs("sponsor <videoId> [categories]\n", stderr); bt_close(core); return 2; }
    const double t = nowMs();
    char* text = nullptr;
    if (bt_sponsor_segments(core, argv[2], argc > 3 && argv[3][0] != '-' ? argv[3] : "sponsor,selfpromo,interaction,intro,outro,preview,hook,filler,music_offtopic,poi_highlight,exclusive_access", &text)) {
      fprintf(stderr, "sponsor: %s\n", bt_last_error(core)); bt_close(core); return 1;
    }
    int n = 0; for (const char* p = text; *p; p++) n += *p == '\n';
    printf("%d stretches in %.0f ms\n", n, nowMs() - t);
    fputs(text, stdout);
    bt_free(text); bt_close(core); return 0;
  }
  if (!strcmp(argv[1], "signout")) {
    const int rc = bt_signout(core);
    puts(rc ? bt_last_error(core) : "signed out");
    bt_close(core); return rc;
  }

  double t0 = nowMs();
  if (!strcmp(argv[1], "comments")) {   // a watch page's comments: --chip N (sort order), --replies N (that comment's replies), --pages N
    if (argc < 3) { fputs("comments needs a video id\n", stderr); bt_close(core); return 2; }
    auto show = [](const bt_list* l) {
      if (*bt_list_field(l, "count")) printf("count: %s\n", bt_list_field(l, "count"));
      for (int i = 0; i < bt_list_comment_count(l); i++) {
        const bt_comment* c = bt_list_comment(l, i); std::string t = c->text; for (char& ch : t) if (ch == '\n') ch = '/';
        printf("%2d %s%-22s %-14s %5s likes %4s replies%s%s%s%s  %.70s\n", i, c->reply ? "  " : "", c->author, c->published, c->likes, c->reply_count,
               c->creator ? " [creator]" : "", c->verified ? " [verified]" : "", c->hearted ? " [hearted]" : "", c->pinned ? " [pinned]" : "", t.c_str());
      }
      if (bt_list_chip_count(l)) { printf("order:"); for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; const char* t = bt_list_chip(l, i, &sel); printf(" %d:%s%s", i, t, sel ? "*" : ""); } printf("\n"); }
    };
    bt_page* page = nullptr; bt_list* l = nullptr;
    if (bt_watch(core, argv[2], &page) || bt_page_comments(core, page, &l)) { fprintf(stderr, "comments failed: %s\n", bt_last_error(core)); bt_page_free(page); bt_close(core); return 1; }
    printf("%d comments in %.0f ms (watch page and comments)\n", bt_list_comment_count(l), nowMs() - t0);
    const int chip = atoi(arg(argc, argv, "--chip", "-1")), rep = atoi(arg(argc, argv, "--replies", "-1"));
    if (chip >= 0) { bt_list* l2 = nullptr; const double t1 = nowMs(); if (bt_list_chip_open(core, l, chip, &l2)) { fprintf(stderr, "order failed: %s\n", bt_last_error(core)); } else { printf("order %d: %d comments in %.0f ms\n", chip, bt_list_comment_count(l2), nowMs() - t1); bt_list_free(l); l = l2; } }
    show(l);
    if (rep >= 0) { bt_list* r = nullptr; const double t1 = nowMs(); if (bt_comment_replies(core, l, rep, &r)) printf("replies failed: %s\n", bt_last_error(core)); else { printf("replies of %d: %d in %.0f ms, more: %d\n", rep, bt_list_comment_count(r), nowMs() - t1, bt_list_has_more(r)); show(r); bt_list_free(r); } }
    for (int n = atoi(arg(argc, argv, "--pages", "0")); n > 0 && bt_list_has_more(l); n--) {
      bt_list* next = nullptr; const double t1 = nowMs();
      if (bt_list_more(core, l, &next)) { printf("next page failed: %s\n", bt_last_error(core)); break; }
      printf("next page: %d comments in %.0f ms\n", bt_list_comment_count(next), nowMs() - t1); show(next); bt_list_free(l); l = next;
    }
    bt_list_free(l); bt_page_free(page); bt_close(core);
    return 0;
  }
  if (!strcmp(argv[1], "state") || !strcmp(argv[1], "act")) {   // the account's like/subscription for a video; an action
    if (argc < (argv[1][0] == 's' ? 3 : 4)) { fputs("state <videoId> | act <action> <id> [extra]\n", stderr); bt_close(core); return 2; }
    int like = 0, sub = 0; char* text = nullptr;
    const int rc = argv[1][0] == 's' ? bt_video_account(core, argv[2], &like, &sub) || (bt_signed_in(core) && bt_video_playlists(core, argv[2], &text))
                 : bt_account_act(core, argv[2], argv[3], argc > 4 && argv[4][0] != '-' ? argv[4] : nullptr, &text);
    if (rc) fprintf(stderr, "failed: %s\n", bt_last_error(core));
    else if (argv[1][0] == 's') printf("like %d  subscribed %d\nplaylists:\n%s\n", like, sub, text ? text : "");
    else printf("done%s%s\n", text && *text ? ": " : "", text ? text : "");
    bt_free(text);
    bt_close(core);
    return rc;
  }
  const bool mine = !strcmp(argv[1], "history") || !strcmp(argv[1], "myplaylists") || !strcmp(argv[1], "myplaylist");
  if (mine || !strcmp(argv[1], "search") || !strcmp(argv[1], "home") || !strcmp(argv[1], "subscriptions") || !strcmp(argv[1], "watch") || !strcmp(argv[1], "channel") || !strcmp(argv[1], "playlist")) {
    // Lists (web client; --tv for tv_simply), --pages N follows next pages, --thumb fetches the first picture.
    auto show = [](const bt_list* l) {
      for (int i = 0; i < bt_list_count(l); i++) {
        const bt_item* it = bt_list_item(l, i);
        if (bt_list_shelf_count(l) && it->shelf >= 0 && (i == 0 || bt_list_item(l, i - 1)->shelf != it->shelf)) { const char* k = ""; const char* t = bt_list_shelf(l, it->shelf, &k); printf("-- %s (%s)\n", t, k); }
        printf("%s %s  %-8s %-12s %-14s %s | %s%s", it->type == 1 ? "S" : it->type == 2 ? "P" : " ", it->type == 2 ? it->playlist_id : it->id,
               it->live == 1 ? "LIVE" : it->live == 2 ? "upcoming" : it->duration, it->views, it->published, it->title, it->channel, *it->channel_avatar || it->type ? "" : " (no avatar)");
        if (it->index >= 0) printf(" #%d", it->index);
        if (it->members) printf(" [members]");
        printf("\n");
      }
      if (*bt_list_message(l)) printf("message: %s\n", bt_list_message(l));
      if (bt_list_chip_count(l)) {
        printf("chips:");
        for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; const char* t = bt_list_chip(l, i, &sel); printf(" %d:%s%s", i, t, sel ? "*" : ""); }
        printf("\n");
      }
    };
    const bool watch = !strcmp(argv[1], "watch") || !strcmp(argv[1], "channel") || !strcmp(argv[1], "playlist"), channel = !strcmp(argv[1], "channel"), search = !strcmp(argv[1], "search");
    const bool playlist = !strcmp(argv[1], "playlist"); const char* list = arg(argc, argv, "--list", nullptr);
    if ((search || watch) && argc < 3) { fputs("search needs a query, watch a video id\n", stderr); bt_close(core); return 2; }
    bt_list* own = nullptr; bt_page* page = nullptr; const bt_list* l = nullptr;
    if (watch) {
      if (channel ? bt_channel(core, argv[2], &page) : playlist ? bt_playlist(core, argv[2], &page)
          : list ? bt_watch_in(core, argv[2], list, atoi(arg(argc, argv, "--index", "-1")), &page) : bt_watch(core, argv[2], &page)) { fprintf(stderr, "page failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
      const int tab = atoi(arg(argc, argv, "--tab", "-1"));
      if (channel && tab >= 0) {   // --tab N: open that tab of the channel instead
        bt_page* p2 = nullptr;
        if (bt_channel_tab(core, page, tab, &p2)) { fprintf(stderr, "tab failed: %s\n", bt_last_error(core)); bt_page_free(page); bt_close(core); return 1; }
        bt_page_free(page); page = p2;
      }
      printf("page in %.0f ms\n", nowMs() - t0);
      for (const char* k : {"title", "views", "short_views", "date", "relative_date", "likes", "channel", "channel_id", "handle", "avatar", "banner", "subscribers", "video_count", "verified", "owner", "owner_id", "updated", "thumbnail",
                            "playlist_id", "playlist_title", "playlist_owner", "playlist_count", "playlist_index"})
        if (*bt_page_field(page, k)) printf("  %-13s %.150s\n", k, bt_page_field(page, k));
      for (int i = 0; i < bt_page_tab_count(page); i++) { int sel = 0; const char* t = bt_page_tab(page, i, &sel); printf("  tab %d: %s%s\n", i, t, sel ? " *" : ""); }
      const std::string d = bt_page_field(page, "description");
      printf("  description   %zu characters: %.160s...\n", d.size(), d.c_str());
      if (*bt_page_field(page, "_comments")) printf("  comments      yes\n");
      if (bt_list_count(bt_page_playlist(page))) { printf("playlist panel: %d entries\n", bt_list_count(bt_page_playlist(page))); const bt_list* pl = bt_page_playlist(page); for (int i = 0; i < bt_list_count(pl) && i < 4; i++) printf("  #%d %s %s %s\n", bt_list_item(pl, i)->index, bt_list_item(pl, i)->id, bt_list_item(pl, i)->duration, bt_list_item(pl, i)->title); }
      l = bt_page_related(page);
      printf("%s: %d\n", playlist ? "videos" : channel ? "items" : "related", bt_list_count(l));
    } else {
      const char* k1 = argv[1];
      if (search ? bt_search(core, argv[2], &own) : !strcmp(k1, "subscriptions") ? bt_subscriptions(core, &own) : !strcmp(k1, "history") ? bt_history(core, &own)
          : !strcmp(k1, "myplaylists") ? bt_my_playlists(core, &own) : !strcmp(k1, "myplaylist") ? bt_my_playlist(core, argc > 2 ? argv[2] : "", &own) : bt_home(core, &own)) { fprintf(stderr, "list failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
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
  if (!strcmp(argv[1], "download")) {   // download <videoId> --out <file without extension> [--itag N] [--aitag N] [--audio-only]
    const char* out = arg(argc, argv, "--out", nullptr);
    if (argc < 3 || !out) { fputs("download <videoId> --out <file without extension> [--itag N (video)] [--aitag N (audio)] [--audio-only | --mp3]\n", stderr); bt_close(core); return 2; }
    bt_video* dv = nullptr;
    if (bt_resolve(core, argv[2], nullptr, &dv)) { fprintf(stderr, "resolve failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    const int vi = atoi(arg(argc, argv, "--itag", "0")), ai = atoi(arg(argc, argv, "--aitag", "0"));
    const bt_format *fv = nullptr, *fa = nullptr;
    for (int i = 0; i < bt_video_format_count(dv); i++) {   // default: the tallest H.264 video and the best AAC audio
      const bt_format* f = bt_video_format(dv, i);
      if (f->height > 0 && strstr(f->mime, "audio") == nullptr && strchr(f->codecs, ',') == nullptr) {
        if (vi ? f->itag == vi : strstr(f->codecs, "avc1") && (!fv || f->height > fv->height || (f->height == fv->height && f->bitrate > fv->bitrate))) fv = f;
      } else if (f->height == 0 && strstr(f->mime, "audio")) {
        if (ai ? f->itag == ai : strstr(f->codecs, "mp4a") && (!fa || f->bitrate > fa->bitrate)) fa = f;
      }
    }
    const bool mp3 = flag(argc, argv, "--mp3");   // the audio re-encoded to MP3
    if (flag(argc, argv, "--audio-only") || mp3) fv = nullptr;
    if (!fv && !fa) { fputs("no such formats\n", stderr); bt_video_free(dv); bt_close(core); return 1; }
    const std::string path = std::string(out) + "." + (mp3 ? "mp3" : bt_download_ext(fv, fa));
    if (bt_use_sabr(dv, fv, fa, forceSabr)) printf("over     SABR\n");
    printf("video    %s\naudio    %s\nfile     %s\n", fv ? (std::to_string(fv->itag) + " " + fv->quality + " " + fv->codecs).c_str() : "-", fa ? (std::to_string(fa->itag) + " " + fa->codecs).c_str() : "-", path.c_str());
    const double d0 = nowMs();
    const int rc = bt_download(core, dv, fv, fa, path.c_str(), [](void*, long long done, long long total) -> int {
      fprintf(stderr, "\r%lld / %lld MB   ", done >> 20, total >> 20); return 0; }, nullptr);
    fputs("\n", stderr);
    if (rc) fprintf(stderr, "download failed: %s\n", bt_download_error()); else printf("saved in %.0f ms\n", nowMs() - d0);
    bt_video_free(dv); bt_close(core);
    return rc;
  }
  if (!strcmp(argv[1], "sabr")) {   // sabr <videoId> --out <base> [--itag N] [--aitag N] [--audio-only] [--start MS] [--compare]
    const char* out = arg(argc, argv, "--out", nullptr);
    if (argc < 3 || !out) { fputs("sabr <videoId> --out <base> [--itag N (video)] [--aitag N (audio, default 140)] [--audio-only] [--start MS] [--compare]\n", stderr); bt_close(core); return 2; }
    bt_video* dv = nullptr;
    if (bt_resolve(core, argv[2], nullptr, &dv)) { fprintf(stderr, "resolve failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    const int vi = atoi(arg(argc, argv, "--itag", "0")), ai = atoi(arg(argc, argv, "--aitag", "140"));
    const bt_format *fv = nullptr, *fa = nullptr;
    for (int i = 0; i < bt_video_format_count(dv); i++) { const bt_format* f = bt_video_format(dv, i); if (vi && f->itag == vi) fv = f; if (f->itag == ai) fa = f; }
    if (flag(argc, argv, "--audio-only")) fv = nullptr;
    if (!fa || (vi && !fv)) { fputs("no such formats\n", stderr); bt_video_free(dv); bt_close(core); return 1; }
    // Each track to <base>.<itag>, written where SABR says its bytes go (no buffer of our own).
    struct Files { const bt_format* f[2]; FILE* fp[2]; long long bytes[2]; } fl{{fa, fv}, {nullptr, nullptr}, {0, 0}};
    for (int k = 0; k < 2; k++) if (fl.f[k]) {
      const std::string p = std::string(out) + "." + std::to_string(fl.f[k]->itag);
      fl.fp[k] = fopen(p.c_str(), "wb");
      if (!fl.fp[k]) { fprintf(stderr, "cannot write %s\n", p.c_str()); bt_video_free(dv); bt_close(core); return 1; }
      printf("%s  %d %s, %lld bytes\n", p.c_str(), fl.f[k]->itag, fl.f[k]->codecs, fl.f[k]->content_length);
    }
    const double d0 = nowMs();
    const int rc = bt_sabr_fetch(core, dv, fv, fa, atoll(arg(argc, argv, "--start", "0")), 1000, [](void* u, const bt_format* f, long long at, const unsigned char* p, size_t n) -> int {
      Files* x = (Files*)u; const int k = f == x->f[0] ? 0 : 1;
      if (seekTo(x->fp[k], at, SEEK_SET) || fwrite(p, 1, n, x->fp[k]) != n) return 1;
      x->bytes[k] += (long long)n;
      return 0;
    }, &fl);
    for (int k = 0; k < 2; k++) if (fl.fp[k]) fclose(fl.fp[k]);
    if (rc) fprintf(stderr, "sabr failed: %s\n", bt_last_error(core));
    printf("%s in %.0f ms: audio %lld bytes, video %lld bytes\n", rc ? "stopped" : "done", nowMs() - d0, fl.bytes[0], fl.bytes[1]);
    // --compare: the same bytes by the format's address (bt_fetch), checked piece by piece against the file.
    int bad = 0;
    if (flag(argc, argv, "--compare")) for (int k = 0; k < 2; k++) if (fl.f[k]) {
      const std::string p = std::string(out) + "." + std::to_string(fl.f[k]->itag);
      FILE* fp = fopen(p.c_str(), "rb");
      struct Cmp { FILE* fp; long long at, diff; std::vector<unsigned char> buf; } cmp{fp, 0, -1, {}};
      long long got = 0; int st = 0;
      const long long total = fl.f[k]->content_length;
      for (long long off = 0; off < total && cmp.diff < 0 && fp; off += 1 << 20) {
        const long long len = total - off < (1 << 20) ? total - off : (1 << 20);
        if (bt_fetch(core, dv, fl.f[k], off, len, [](void* u, const unsigned char* d, size_t n) -> int {
              Cmp* c = (Cmp*)u; c->buf.resize(n);
              if (fread(c->buf.data(), 1, n, c->fp) != n) { c->diff = c->at; return 1; }
              for (size_t i = 0; i < n; i++) if (c->buf[i] != d[i]) { c->diff = c->at + (long long)i; return 1; }
              c->at += (long long)n; return 0; }, &cmp, &got, &st) && cmp.diff < 0) { fprintf(stderr, "plain fetch failed: %s\n", bt_last_error(core)); bad = 1; break; }
      }
      if (fp) fclose(fp);
      if (cmp.diff >= 0) { printf("itag %d: DIFFERENT from byte %lld\n", fl.f[k]->itag, cmp.diff); bad = 1; }
      else if (!bad) printf("itag %d: identical to the plain download, %lld bytes\n", fl.f[k]->itag, cmp.at);
    }
    bt_video_free(dv); bt_close(core);
    return rc || bad;
  }
  if (!strcmp(argv[1], "sabrplay")) {   // sabrplay <videoId> --itag N [--aitag N] --ref BASE [--plan "0:2,50:3,10:3,90:-1"]
    // Reads both tracks through the SABR streams as a player does, each on its own thread: per step, a seek to a share
    // of the file (percent) and that many MB read (-1: to the end). Every byte is checked against BASE.<itag> (files
    // already known identical to the plain download, from "sabr --compare").
    const char* ref = arg(argc, argv, "--ref", nullptr);
    if (argc < 3 || !ref) { fputs("sabrplay <videoId> --itag N [--aitag N] --ref BASE [--plan \"0:2,50:3,10:3,90:-1\"]\n", stderr); bt_close(core); return 2; }
    bt_video* dv = nullptr;
    if (bt_resolve(core, argv[2], nullptr, &dv)) { fprintf(stderr, "resolve failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
    const int vi = atoi(arg(argc, argv, "--itag", "0")), ai = atoi(arg(argc, argv, "--aitag", "140"));
    const bt_format *fv = nullptr, *fa = nullptr;
    for (int i = 0; i < bt_video_format_count(dv); i++) { const bt_format* f = bt_video_format(dv, i); if (vi && f->itag == vi) fv = f; if (f->itag == ai) fa = f; }
    if (!fa || (vi && !fv)) { fputs("no such formats\n", stderr); bt_video_free(dv); bt_close(core); return 1; }
    struct Step { int pct; long long mb; };
    std::vector<Step> plan;
    for (const char* p = arg(argc, argv, "--plan", "0:2,50:3,10:3,90:-1"); *p;) { Step st{atoi(p), 0}; const char* c = strchr(p, ':'); st.mb = c ? atoll(c + 1) : 1; plan.push_back(st); p = strchr(p, ','); if (!p) break; p++; }
    struct Run { const bt_format* f; bt_stream* s; FILE* ref; long long read = 0, bad = -1; std::string err; double ms = 0; };
    Run runs[2] = {{fa, bt_sabr_stream_open(core, dv, fv, fa, 1, 4 << 20), nullptr}, {fv, fv ? bt_sabr_stream_open(core, dv, fv, fa, 0, 4 << 20) : nullptr, nullptr}};
    if (!runs[0].s || (fv && !runs[1].s)) { fprintf(stderr, "sabr stream: %s\n", bt_last_error(core)); bt_video_free(dv); bt_close(core); return 1; }
    const double d0 = nowMs();
    std::vector<std::thread> th;
    for (Run& r : runs) if (r.s) th.emplace_back([&r, &plan, ref, d0, core] {
      r.ref = fopen((std::string(ref) + "." + std::to_string(r.f->itag)).c_str(), "rb");
      if (!r.ref) { r.err = "no reference file"; return; }
      std::vector<unsigned char> buf(256 << 10), want(256 << 10);
      const long long size = bt_stream_size(r.s);
      for (const Step& st : plan) {
        const long long at = size * st.pct / 100;
        if (bt_stream_seek(r.s, at) != at) { r.err = "seek failed"; return; }
        seekTo(r.ref, at, SEEK_SET);
        long long left = st.mb < 0 ? size - at : (st.mb << 20), pos = at;
        const double t0 = nowMs(); double first = -1;
        while (left > 0) {
          const long long n = bt_stream_read(r.s, buf.data(), left < (long long)buf.size() ? left : (long long)buf.size());
          if (n < 0) { r.err = bt_last_error(core); return; }
          if (n == 0) break;
          if (first < 0) first = nowMs() - t0;
          if (fread(want.data(), 1, (size_t)n, r.ref) != (size_t)n || memcmp(want.data(), buf.data(), (size_t)n)) { r.bad = pos; return; }
          pos += n; left -= n; r.read += n;
        }
        printf("itag %d: %3d%% (byte %lld): first bytes in %.0f ms, %lld MB in %.0f ms\n", r.f->itag, st.pct, at, first, (pos - at) >> 20, nowMs() - t0);
      }
      r.ms = nowMs() - d0;
    });
    for (std::thread& t : th) t.join();
    int rc = 0;
    for (Run& r : runs) if (r.s) {
      long long net = 0, busy = 0; bt_stream_stats(r.s, &net, &busy);
      if (r.bad >= 0) { printf("itag %d: DIFFERENT at byte %lld\n", r.f->itag, r.bad); rc = 1; }
      else if (!r.err.empty()) { printf("itag %d: failed: %s\n", r.f->itag, r.err.c_str()); rc = 1; }
      else printf("itag %d: all %lld bytes read identical; %lld bytes over the network; %.0f ms\n", r.f->itag, r.read, net, r.ms);
      if (r.ref) fclose(r.ref);
    }
    for (Run& r : runs) if (r.s) bt_stream_close(r.s);
    bt_video_free(dv); bt_close(core);
    return rc;
  }
  bt_video* v = nullptr;
  if (flag(argc, argv, "--prepare")) {   // as an app does when idle: read the player version ahead
    const double p0 = nowMs();
    if (bt_prepare_playback(core)) fprintf(stderr, "prepare failed: %s\n", bt_last_error(core));
    else printf("prepared in %.0f ms\n", nowMs() - p0);
    t0 = nowMs();
  }
  if (bt_resolve(core, argv[1], arg(argc, argv, "--client", nullptr), &v)) { fprintf(stderr, "resolve failed: %s\n", bt_last_error(core)); bt_close(core); return 1; }
  double tResolve = nowMs() - t0;
  printf("title    %s\nauthor   %s\nlength   %s s\nclient   %s\nplayer   %s (%s; page names %s), sts %s\nresolve  %.0f ms\npot      %s (integrity token %s bytes)\n", bt_video_field(v, "title"), bt_video_field(v, "author"), bt_video_field(v, "length_seconds"),
         bt_video_field(v, "client"), bt_video_field(v, "player_used"), bt_video_field(v, "player_source"), bt_video_field(v, "player"), bt_video_field(v, "sts"), tResolve, bt_video_field(v, "pot"), bt_video_field(v, "pot_integrity_bytes"));
  if (*bt_video_field(v, "live") && strcmp(bt_video_field(v, "live"), "0")) printf("live     %s\nhls      %s\ndash     %s\n", bt_video_field(v, "live"), bt_video_field(v, "hls"), bt_video_field(v, "dash"));
  const int n = bt_video_format_count(v), wantItag = atoi(arg(argc, argv, "--itag", "0"));
  const bt_format* pick = nullptr;
  for (int i = 0; i < bt_video_caption_count(v); i++) { const bt_caption* cp = bt_video_caption(v, i); printf("subtitle %-8s %s%s\n", cp->language, cp->name, cp->automatic ? " (automatic)" : ""); }
  if (flag(argc, argv, "--subtitle") && bt_video_caption_count(v)) {   // fetch the first track and show its start
    char* d = nullptr; size_t sz = 0;
    if (bt_caption_fetch(core, v, 0, &d, &sz)) printf("subtitle fetch failed: %s\n", bt_last_error(core));
    else { printf("subtitle %zu bytes:\n%.300s\n", sz, d); bt_free(d); }
  }
  printf("sabr     %s\nthumb    %s\n", *bt_video_field(v, "sabr_url") ? "address given" : "none", bt_video_field(v, "thumbnail"));
  printf("formats  %d\n", n);
  for (int i = 0; i < n; i++) {
    const bt_format* f = bt_video_format(v, i);
    printf("  %4d  %-11s %-16s %-8s %9lld bps %11lld bytes%s\n", f->itag, f->mime, f->codecs, f->height ? f->quality : "audio", f->bitrate, f->content_length, *f->url ? "" : "  (SABR only)");
    if (f->audio_track) printf("        track %s %s (%s)\n", f->audio_track == 1 ? "original" : f->audio_track == 2 ? "default " : "dub     ", f->audio_language, f->audio_track_name);
    if (wantItag ? f->itag == wantItag : (!strncmp(f->codecs, "avc1", 4) && f->height <= 720 && f->content_length > 0 && (!pick || f->content_length > pick->content_length))) pick = f;
  }
  if (flag(argc, argv, "--report")) {   // viewing reports as the app sends them: started, then watched 0-30 s and stopped
    const int a1 = bt_report_start(core, v), a2 = a1 ? 1 : bt_report_watched(core, v, 0, 30, 30, 1, 1);
    printf("reports  %s\n", a1 || a2 ? bt_last_error(core) : "sent (started; watched 0-30 s)");
  }
  const double mb = atof(arg(argc, argv, "--mb", "0"));
  int rc = 0;
  if (mb > 0 && !strcmp(bt_video_field(v, "live"), "1")) {   // live: read the joined stream (bt_live_open)
    const char* outPath = arg(argc, argv, "--out", nullptr);
    FILE* out = outPath ? fopen(outPath, "wb") : nullptr;
    double t1 = nowMs();
    bt_stream* s = bt_live_open(core, v, 720);
    long long want = (long long)(mb * 1048576.0), total = 0, k = 0; static char buf[1 << 16];
    double first = 0;
    while (s && total < want && (k = bt_stream_read(s, buf, sizeof buf)) > 0) { if (!first) first = nowMs() - t1; if (out) fwrite(buf, 1, (size_t)k, out); total += k; }
    if (k < 0 || !s) { fprintf(stderr, "live failed: %s\n", bt_last_error(core)); rc = 1; }
    printf("live     %dp: %lld bytes in %.0f ms, first bytes after %.0f ms%s%s\n", bt_live_height(s), total, nowMs() - t1, first, outPath ? ", saved to " : "", outPath ? outPath : "");
    bt_stream_close(s);
    if (out) fclose(out);
  } else if (mb > 0 && flag(argc, argv, "--stream-test")) {
    // The read-ahead stream (as the player reads it: 64 KiB reads, seeks back and forth) against plain range requests
    // of the same bytes. BT_TEST_RATE_FILE slows downloads so that reads land in chunks still arriving.
    if (!pick) { fputs("no format to fetch\n", stderr); return 1; }
    long long want = (long long)(mb * 1048576.0);
    if (want > pick->content_length) want = pick->content_length;
    std::string ref;
    auto app = [](void* u, const unsigned char* p, size_t n) -> int { ((std::string*)u)->append((const char*)p, n); return 0; };
    for (long long off = 0; off < want && !rc;) { long long len = want - off < 1048576 ? want - off : 1048576, got = 0; int st = 0; if (bt_fetch(core, v, pick, off, len, app, &ref, &got, &st) || got != len) rc = 1; off += len; }
    if (rc) { fprintf(stderr, "reference fetch failed: %s\n", bt_last_error(core)); bt_video_free(v); bt_close(core); return 1; }
    bt_stream* s = nullptr;
    if (flag(argc, argv, "--sabr")) {   // over SABR; a video track goes with the AAC audio, as the player pairs them
      const bool audio = strstr(pick->mime, "audio") != nullptr;
      const bt_format* fa = audio ? pick : nullptr;
      for (int i = 0; !fa && i < bt_video_format_count(v); i++) if (bt_video_format(v, i)->itag == 140) fa = bt_video_format(v, i);
      s = bt_use_sabr(v, audio ? nullptr : pick, fa, 1) ? bt_sabr_stream_open(core, v, audio ? nullptr : pick, fa, audio, 4 << 20) : nullptr;
      if (!s) { fprintf(stderr, "no SABR for this format: %s\n", bt_last_error(core)); bt_video_free(v); bt_close(core); return 1; }
      printf("stream   over SABR\n");
    } else s = bt_stream_open(core, v, pick, 4 << 20);
    const long long plan[][2] = {{0, 300000}, {want / 2, 400000}, {want / 2 - 200000, 100000}, {1500000, 700000}, {want - 500000, 500000}, {100000, 1200000}};
    long long checked = 0, bad = 0; static char buf[1 << 16];
    double t1 = nowMs();
    for (auto& step : plan) {
      long long at = step[0], left = step[1];
      if (at < 0) at = 0;
      if (at + left > want) left = want - at;
      if (bt_stream_seek(s, at) != at) { fprintf(stderr, "seek to %lld failed\n", at); rc = 1; break; }
      while (left > 0) {
        const long long k = bt_stream_read(s, buf, left < (long long)sizeof buf ? left : (long long)sizeof buf);
        if (k <= 0) { fprintf(stderr, "read at %lld failed: %s\n", at, bt_last_error(core)); rc = 1; break; }
        for (long long i = 0; i < k; i++) if (buf[i] != ref[(size_t)(at + i)]) { if (!bad) fprintf(stderr, "first difference at byte %lld\n", at + i); bad++; }
        checked += k; at += k; left -= k;
      }
      if (rc) break;
    }
    long long nb = 0, nms = 0; bt_stream_stats(s, &nb, &nms);
    bt_stream_close(s);
    printf("stream   itag %d: %lld bytes checked in %.0f ms, %lld differ; downloaded %lld bytes in %lld ms (%.1f Mbps)\n", pick->itag, checked, nowMs() - t1, bad, nb, nms, nms ? nb * 8.0 / nms / 1000 : 0.0);
    if (bad) rc = 1;
  } else if (mb > 0) {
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
