/* BoxTube core: C API. No UI dependency. One bt_core per process. Calls may come from any thread: script work
   (resolve, lists) runs one call at a time, media and picture downloads run in parallel. */
#ifndef BOXTUBE_H
#define BOXTUBE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct bt_core bt_core;
typedef struct bt_video bt_video;

typedef struct bt_config {
  const char* root_dir;   /* where the scripts are: <root>/harness/js and <root>/core/js */
  const char* data_dir;   /* writable: player cache */
  const char* ca_file;    /* PEM bundle of trusted roots; NULL = on Windows the Windows root store plus
                             <root>/core/certs/cacert.pem (Mozilla's roots, from curl.se), elsewhere curl's default */
  void (*log)(void* user, const char* line);   /* optional progress / diagnostics */
  void* log_user;
  /* PO token on the TV path (one token per session, bound to its visitor data, kept across resolves).
     Today YouTube does not ask for it on TV download links, so by default it is only made when needed:
     0 = when needed (default): minted only after a download is refused for longer than the early-refusal window,
         then kept and attached while fresh; 1 = never; 2 = always (minted at resolve; resolve fails without it). */
  int pot_mode;
  /* Where video lists come from: 0 = the web client, the same results and pages as youtube.com (default);
     1 = the TV client tv_simply: small answers, one page, no watch page data (for small devices). */
  int lists;
  /* Viewing reports: 0 = sent, as YouTube's own player sends them (default); 1 = never. They are what makes the
     logged-out home page a feed: YouTube keeps the history with the anonymous visitor of the session file. */
  int no_reports;
} bt_config;

typedef struct bt_format {
  int itag;
  const char* mime;        /* "video/mp4", "audio/webm" */
  const char* codecs;      /* "avc1.4D401F", "opus" */
  int width, height, fps;  /* 0 for audio */
  long long bitrate;       /* bits per second */
  long long content_length;/* bytes; 0 if unknown */
  int audio_sample_rate, audio_channels;
  const char* quality;     /* "720p60", "" for audio */
  const char* url;         /* ready to fetch: n and signature solved */
} bt_format;

bt_core* bt_open(const bt_config* cfg);
void bt_close(bt_core* c);
const char* bt_last_error(bt_core* c);

/* client: "tv_simply" (default when NULL) or "tv_samsung". Returns 0 on success. */
int bt_resolve(bt_core* c, const char* video_id, const char* client, bt_video** out);
void bt_video_free(bt_video* v);
/* Viewing reports for a resolved video, as YouTube's player sends them (see bt_config.no_reports). start: once playback
   has begun. watched: a stretch [from, to] seconds that was played, position = where playback is now; send one at
   least every 40 s of playing and when playback pauses or ends (final = 1 when this viewing is over). Any thread. */
int bt_report_start(bt_core* c, const bt_video* v);
int bt_report_watched(bt_core* c, const bt_video* v, double from, double to, double position, int paused, int final);
/* fields: id, title, author, length_seconds, client, player (the version the page names), player_used ("<id>-<build>"
   actually solved with), player_source (cached | built | fallback), sts, user_agent,
   pot ("minted", "cached", "none" or "failed: <reason>"), pot_integrity_bytes (grade; 60 = clean, over 64 = poor) */
const char* bt_video_field(const bt_video* v, const char* name);
int bt_video_format_count(const bt_video* v);
const bt_format* bt_video_format(const bt_video* v, int index);

/* Fetch bytes [offset, offset+length) of a format. cb returns 0 to continue, non-zero to stop.
   A refusal (403) in the first seconds after bt_resolve is retried; see report/notes-player-slicing.md.
   Returns 0 on success; *got = bytes delivered, *http_status = last HTTP status. */
typedef int (*bt_data_cb)(void* user, const unsigned char* data, size_t n);
int bt_fetch(bt_core* c, const bt_video* v, const bt_format* f, long long offset, long long length,
             bt_data_cb cb, void* user, long long* got, int* http_status);

/* Read-ahead reader over one format, for players that pull bytes (libmpv stream callbacks). It downloads 1 MiB
   ranges ahead of the read position on its own thread and drops what lies behind. One thread reads; cancel may be
   called from any thread. The bt_video must outlive its streams. readahead_bytes 0 = 8 MiB.
   bt_fetch and the streams may run on several threads at once; bt_resolve serialises with them where needed. */
typedef struct bt_stream bt_stream;
bt_stream* bt_stream_open(bt_core* c, const bt_video* v, const bt_format* f, long long readahead_bytes);
long long bt_stream_read(bt_stream* s, void* buf, long long n);   /* blocks; bytes read, 0 at the end, -1 on error or cancel */
long long bt_stream_seek(bt_stream* s, long long pos);            /* new position, or -1 */
long long bt_stream_size(bt_stream* s);
void bt_stream_cancel(bt_stream* s);                                /* wakes a blocked read, which then returns -1 */
void bt_stream_close(bt_stream* s);

/* Video lists: search results, the home page, related videos. Logged out; see bt_config.lists for the source.
   Playlists, Shorts and ads are left out for now. */
typedef struct bt_item {
  const char* id;
  const char* title;
  const char* channel;
  const char* duration;    /* "7:45", "" for live and upcoming */
  const char* views;       /* "11M views", as YouTube words it */
  const char* published;   /* "7 years ago" */
  const char* thumbnail;   /* 16:9 picture (up to 720 pixels wide on the web lists); fetch with bt_image */
  int length_seconds;      /* 0 if unknown or live */
  int live;                /* 0 = recorded, 1 = live now, 2 = upcoming */
  const char* channel_id;  /* "UC...", "" if not given */
  const char* channel_avatar; /* picture address, "" if not given */
  const char* snippet;     /* description excerpt shown in search results, "" if none */
  int shelf;               /* index of its shelf (bt_list_shelf), -1 when the list has none */
} bt_item;
typedef struct bt_list bt_list;
int bt_search(bt_core* c, const char* query, bt_list** out);   /* 0 on success */
int bt_home(bt_core* c, bt_list** out);
int bt_list_count(const bt_list* l);
/* The page's own message when it has no videos ("Try searching to get started\nStart watching videos ..."), else "". */
const char* bt_list_message(const bt_list* l);
int bt_list_has_more(const bt_list* l);
/* The next page of the same list (web lists only). */
int bt_list_more(bt_core* c, const bt_list* l, bt_list** out);
/* Topic chips of the home page ("All", "Music", ...). bt_list_chip_open gives the videos for one; a chip without a
   page ("All" on the home page itself) gives bt_home. */
/* Shelves: a channel's home tab groups its videos under titles ("Popular videos", ...). kind: "shelf", or "featured"
   for the channel's featured video (title ""). Only shelves with videos are listed. */
int bt_list_shelf_count(const bt_list* l);
const char* bt_list_shelf(const bt_list* l, int index, const char** kind);
int bt_list_chip_count(const bt_list* l);
const char* bt_list_chip(const bt_list* l, int index, int* selected);
int bt_list_chip_open(bt_core* c, const bt_list* l, int index, bt_list** out);
const bt_item* bt_list_item(const bt_list* l, int index);
void bt_list_free(bt_list* l);

/* The watch page around the player (web client): fields title, views ("11,048,005 views"), short_views, date
   ("Premiered Apr 4, 2019"), relative_date, likes ("382K"), channel, channel_id, avatar, subscribers ("578K subscribers"),
   verified ("1"/"0"), description (full text). Related videos: the first page; bt_list_more gives the next. */
typedef struct bt_page bt_page;
int bt_watch(bt_core* c, const char* video_id, bt_page** out);
const char* bt_page_field(const bt_page* p, const char* name);
const bt_list* bt_page_related(const bt_page* p);
#define bt_page_list bt_page_related   /* a channel page: the videos of its tab */

/* A channel page (web client), opened on its Home tab: fields channel_id, title, handle ("@BlenderStudio"), subscribers
   ("578K subscribers"), video_count ("296 videos"), verified, avatar, banner, description. Its tabs (those shown so far:
   Home, Videos, Live) open with bt_channel_tab. The tab's videos: bt_page_list, with shelves on Home, sort chips on
   Videos and Live, next pages with bt_list_more. */
int bt_channel(bt_core* c, const char* channel_id, bt_page** out);
int bt_page_tab_count(const bt_page* p);
const char* bt_page_tab(const bt_page* p, int index, int* selected);
int bt_channel_tab(bt_core* c, const bt_page* p, int index, bt_page** out);
void bt_page_free(bt_page* p);

/* Picture bytes (JPEG, WebP) for thumbnails and avatars: https on hosts ending .ytimg.com or .ggpht.com, and
   yt3.googleusercontent.com only. Any thread.
   Returns 0 on success; *data is freed with bt_free. */
int bt_image(bt_core* c, const char* url, unsigned char** data, size_t* size);
void bt_free(void* p);

#ifdef __cplusplus
}
#endif
#endif
