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
     YouTube asks for it on some videos only (past their first 60 s), so by default it is only made when needed:
     0 = when needed (default): minted only when a download is refused (403), at the first refusal,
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
  /* Audio of a video with several tracks (YouTube's dubs): 0 the only track, 1 the original, 2 YouTube's default
     (not the original), 3 another dub; its language ("en-US") and name ("English (United States) original"). */
  int audio_track;
  const char* audio_language;
  const char* audio_track_name;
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
/* Subtitles of the video: language ("en"), name ("English (auto-generated)"), automatic 1 for speech recognition,
   url of the WebVTT text. bt_caption_fetch downloads it (NUL-terminated; bt_free). */
typedef struct bt_caption { const char* language; const char* name; int automatic; const char* url; } bt_caption;
int bt_video_caption_count(const bt_video* v);
const bt_caption* bt_video_caption(const bt_video* v, int index);
int bt_caption_fetch(bt_core* c, const bt_video* v, int index, char** text, size_t* size);

/* Fetch bytes [offset, offset+length) of a format. cb returns 0 to continue, non-zero to stop; it is also called
   with n = 0 a few times a second, also while nothing arrives, to ask whether to go on.
   A refusal (403) in the first seconds after bt_resolve is retried; see report/notes-player-slicing.md.
   Returns 0 on success; *got = bytes delivered, *http_status = last HTTP status. */
typedef int (*bt_data_cb)(void* user, const unsigned char* data, size_t n);
int bt_fetch(bt_core* c, const bt_video* v, const bt_format* f, long long offset, long long length,
             bt_data_cb cb, void* user, long long* got, int* http_status);

/* SABR (report/plan-sabr.md): the tracks over YouTube's streaming protocol instead of their addresses, for videos
   whose answer has a SABR address (bt_video_field "sabr_url"). audio, and video if not NULL, from start_ms; cb gets
   every byte of both with its offset in its file (in order within a segment, segments as the server sends them,
   about 10 s of both tracks per request); it returns non-zero to stop. Ends at the end of the video, when cb stops,
   or after max_requests. Nothing is kept here: memory stays a few kilobytes. Returns 0 on success. */
typedef int (*bt_sabr_cb)(void* user, const bt_format* f, long long offset, const unsigned char* data, size_t n);
int bt_sabr_fetch(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio, long long start_ms,
                  int max_requests, bt_sabr_cb cb, void* user);

/* Saves a video to a file: a video format and an audio format downloaded side by side and joined into one file
   without re-encoding; path's extension picks the container (bt_download_ext gives the one that holds both). A path
   ending in .mp3 with no video gets the audio re-encoded to MP3 at 192 kbps.
   video NULL: the audio alone; audio NULL: the video alone. While downloading, the parts are kept next to path
   (path.v.part, path.a.part) and removed after. progress (may be NULL) gets the bytes done and the total (0 if
   unknown) a few times a second, on the calling thread; it returns non-zero to cancel. Blocks; 0 on success, else
   bt_download_error (this thread) says why ("cancelled" when cancelled). */
typedef int (*bt_progress_cb)(void* user, long long done, long long total);
int bt_download(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio, const char* path,
                bt_progress_cb progress, void* user);
const char* bt_download_error(void);
/* "mp4" for H.264 video, "mkv" for VP9 and AV1; the audio alone: "m4a" (AAC) or "opus". */
const char* bt_download_ext(const bt_format* video, const bt_format* audio);

/* Read-ahead reader over one format, for players that pull bytes (app/player/reader.h; libmpv's stream callbacks). It downloads 1 MiB
   ranges ahead of the read position on its own thread and drops what lies behind. One thread reads; cancel may be
   called from any thread. The bt_video must outlive its streams. readahead_bytes 0 = 8 MiB.
   bt_fetch and the streams may run on several threads at once; bt_resolve serialises with them where needed. */
typedef struct bt_stream bt_stream;
bt_stream* bt_stream_open(bt_core* c, const bt_video* v, const bt_format* f, long long readahead_bytes);
long long bt_stream_read(bt_stream* s, void* buf, long long n);   /* blocks; bytes read, 0 at the end, -1 on error or cancel */
long long bt_stream_seek(bt_stream* s, long long pos);            /* new position, or -1 */
long long bt_stream_size(bt_stream* s);
void bt_stream_cancel(bt_stream* s);                                /* wakes a blocked read, which then returns -1 */
/* The same over SABR (report/plan-sabr.md): the two streams of a playback, opened one call each (want_audio 1 for the
   audio track, 0 for the video track) with the same video and audio formats, share one SABR session. video may be
   NULL for audio alone. Read, seek, size, cancel, stats and close as above. NULL if the video has no SABR address. */
bt_stream* bt_sabr_stream_open(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio,
                               int want_audio, long long readahead_bytes);
/* Whether to read video and audio (either may be NULL) over SABR: the video has a SABR address, neither is muxed, and
   one of them has no address of its own (url ""), or force (a test switch). */
int bt_use_sabr(const bt_video* v, const bt_format* video, const bt_format* audio, int force);
/* The test switch for downloads (bt_download): on, they go over SABR whenever the video has a SABR address. */
void bt_force_sabr(bt_core* c, int on);
int bt_sabr_forced(bt_core* c);
void bt_stream_close(bt_stream* s);
/* What the stream has downloaded so far: bytes, and the milliseconds spent downloading them (request to last byte,
   summed over its requests; idle time while the read-ahead is full is not counted). bytes * 8000 / ms is the speed
   the network gave this stream. Returns 0, or -1 for no stream. */
int bt_stream_stats(bt_stream* s, long long* bytes, long long* busy_ms);
/* A live broadcast (bt_video_field(v, "live") is "1"): its HLS variant up to max_height, from a few segments behind the
   newest, joined into one endless MPEG-TS stream (video and audio together). Not seekable: bt_stream_seek fails and
   bt_stream_size gives -1. bt_stream_read returns 0 once the broadcast has sent nothing new for about a minute.
   bt_live_height: the chosen variant's height once known, else 0. */
bt_stream* bt_live_open(bt_core* c, const bt_video* v, int max_height);
int bt_live_height(bt_stream* s);

/* Video lists: search results, the home page, related videos. Logged out; see bt_config.lists for the source.
   Playlists, Shorts and ads are left out for now. */
typedef struct bt_item {
  const char* id;
  const char* title;
  const char* channel;
  const char* duration;    /* "7:45", "" for live and upcoming */
  const char* views;       /* "11M views", as YouTube words it */
  const char* published;   /* "7 years ago" */
  const char* thumbnail;   /* 16:9 picture (up to 720 pixels wide on the web lists); fetch with bt_image_start */
  int length_seconds;      /* 0 if unknown or live */
  int live;                /* 0 = recorded, 1 = live now, 2 = upcoming */
  const char* channel_id;  /* "UC...", "" if not given */
  const char* channel_avatar; /* picture address, "" if not given */
  const char* snippet;     /* description excerpt shown in search results, "" if none */
  int shelf;               /* index of its shelf (bt_list_shelf), -1 when the list has none */
  int type;                /* 0 video, 1 Short (vertical; thumbnail 9:16), 2 playlist (id ""; playlist_id; views holds the
                              video count "17 videos", published its second line) */
  const char* playlist_id; /* a playlist; for a video, the playlist it is listed in (a playlist page), else "" */
  int index;               /* a video's position in that playlist, from 0; -1 if none */
  int members;             /* 1: for the channel's paying members only ("Members only") */
} bt_item;
typedef struct bt_list bt_list;
int bt_search(bt_core* c, const char* query, bt_list** out);   /* 0 on success */
/* The home page: while signed in, the account's own (from the TV client, as titled shelves), with the TV app's sections
   as chips (Home, Music, Gaming, News, Sports, Live, Podcasts). */
int bt_home(bt_core* c, bt_list** out);
/* The signed-in account's subscriptions feed (newest videos of the channels it follows); fails when logged out. */
int bt_subscriptions(bt_core* c, bt_list** out);
/* More of the signed-in account's own (all fail when logged out): its watch history; its playlists (Watch later, Liked
   videos and its own, as playlist items); the videos of one of them ("WL", "LL" or an id from bt_my_playlists; an
   empty one has bt_list_message). */
int bt_history(bt_core* c, bt_list** out);
int bt_my_playlists(bt_core* c, bt_list** out);
int bt_my_playlist(bt_core* c, const char* playlist_id, bt_list** out);
/* The account's like for a video (1 liked, -1 disliked, 0 neither) and whether it follows the video's channel. */
int bt_video_account(bt_core* c, const char* video_id, int* like, int* subscribed);
/* The playlists a video can be saved to (Watch later and the account's own): text, one line each,
   "playlistId\ttitle\tcontains (1/0)\tprivacy"; free with bt_free. */
int bt_video_playlists(bt_core* c, const char* video_id, char** text);
/* The channels the account follows, as the site's side menu lists them (needs the web sign-in): text, one line each,
   "channelId\tname\tpicture\tnew videos (1/0)"; free with bt_free. */
int bt_subscribed_channels(bt_core* c, char** text);
/* Acts on the account: "like", "dislike", "removelike", "watchlater_add", "watchlater_remove" (id: a video);
   "playlist_add", "playlist_remove" (id: a video, extra: the playlist); "subscribe", "unsubscribe" (id: a channel,
   UC...); "playlist_create" (id: its title, extra: a video to put in it or NULL; private; result: its id);
   "playlist_delete" (id: one of the account's own playlists, PL...). result
   (may be NULL): what the action answers, "" for most; free with bt_free. */
int bt_account_act(bt_core* c, const char* action, const char* id, const char* extra, char** result);
/* SponsorBlock (sponsor.ajay.app, database CC BY-NC-SA 4.0): the stretches of a video its users have marked. Looked up
   by the first 5 hex characters of the id's SHA-256, so the server does not learn which video; no cookies.
   categories: comma-separated names (sponsor, selfpromo, interaction, intro, outro, preview, hook, filler,
   music_offtopic, poi_highlight, exclusive_access). text: one line per stretch, by start,
   "start\tend\tcategory\taction\tvideoDuration" (seconds; action skip, mute, full or poi; videoDuration: the
   video's length when the stretch was marked, 0 if unknown); "" when none are known. Free with bt_free. Blocks
   (at most about 10 s); any thread. */
int bt_sponsor_segments(bt_core* c, const char* video_id, const char* categories, char** text);
int bt_list_count(const bt_list* l);
/* The page's own message when it has no videos ("Try searching to get started\nStart watching videos ..."), else "". */
const char* bt_list_message(const bt_list* l);
int bt_list_has_more(const bt_list* l);
/* The next page of the same list (web lists only). */
int bt_list_more(bt_core* c, const bt_list* l, bt_list** out);
/* Topic chips of the home page ("All", "Music", ...). bt_list_chip_open gives the videos for one; a chip without a
   page ("All" on the home page itself) gives bt_home. */
/* Shelves: titled groups of items. A channel's home tab groups its videos ("Popular videos", ...: kind "shelf"; its
   featured video: kind "featured", title ""). Other pages have Shorts shelves (kind "shorts") and the home page titled
   shelves ("shelf") among their results; the results after such a shelf form a run of kind "list" (title ""). Items
   before the first shelf have shelf -1. Only shelves with items are listed; each page of a list numbers its own. */
int bt_list_shelf_count(const bt_list* l);
const char* bt_list_shelf(const bt_list* l, int index, const char** kind);
int bt_list_chip_count(const bt_list* l);
const char* bt_list_chip(const bt_list* l, int index, int* selected);
int bt_list_chip_open(bt_core* c, const bt_list* l, int index, bt_list** out);
const bt_item* bt_list_item(const bt_list* l, int index);
/* A list's own fields: comments have "count" ("12,129 Comments", first page only). "" if absent. */
const char* bt_list_field(const bt_list* l, const char* name);
void bt_list_free(bt_list* l);

/* Comments (web client), in a bt_list of their own: bt_page_comments opens a watch page's (1 with an error when it
   has none: turned off, or a live broadcast). Sort order: the list's chips ("Top", "Newest"), opened with
   bt_list_chip_open. Next pages: bt_list_more. A comment's replies: bt_comment_replies, a list of their own with next
   pages ("Show more replies") through bt_list_more. */
typedef struct bt_comment {
  const char* id;
  const char* author;       /* "@handle" */
  const char* channel_id;
  const char* avatar;
  const char* published;    /* "7 years ago", "2 days ago (edited)" */
  const char* likes;        /* "38K", "" for none */
  const char* reply_count;  /* "184", "" for none */
  const char* text;         /* with newlines */
  int creator, verified, hearted, pinned;   /* by the video's creator; verified author; hearted by the creator; pinned */
  int reply;                /* 1 for a reply */
} bt_comment;
int bt_list_comment_count(const bt_list* l);
const bt_comment* bt_list_comment(const bt_list* l, int index);
int bt_comment_replies(bt_core* c, const bt_list* l, int index, bt_list** out);

/* The watch page around the player (web client): fields title, views ("11,048,005 views"), short_views, date
   ("Premiered Apr 4, 2019"), relative_date, likes ("382K"), channel, channel_id, avatar, subscribers ("578K subscribers"),
   verified ("1"/"0"), description (full text). Related videos: the first page; bt_list_more gives the next. */
typedef struct bt_page bt_page;
int bt_watch(bt_core* c, const char* video_id, bt_page** out);
/* The watch page of a video in a playlist (index from 0, or -1 to let YouTube find it): fields also playlist_id,
   playlist_title, playlist_owner, playlist_count, playlist_index; the panel's entries: bt_page_playlist. */
int bt_watch_in(bt_core* c, const char* video_id, const char* playlist_id, int index, bt_page** out);
const bt_list* bt_page_playlist(const bt_page* p);   /* empty outside a playlist */
int bt_page_comments(bt_core* c, const bt_page* p, bt_list** out);
/* A playlist page: fields playlist_id, title, owner, owner_id, avatar, video_count ("43 videos"), views, updated,
   description, thumbnail; its videos in bt_page_list (each with playlist_id and index), next pages with bt_list_more. */
int bt_playlist(bt_core* c, const char* playlist_id, bt_page** out);
const char* bt_page_field(const bt_page* p, const char* name);
const bt_list* bt_page_related(const bt_page* p);
#define bt_page_list bt_page_related   /* a channel page: the videos of its tab */

/* A channel page (web client), opened on its Home tab: fields channel_id, title, handle ("@BlenderStudio"), subscribers
   ("578K subscribers"), video_count ("296 videos"), verified, avatar, banner, description. Its tabs (those shown so far:
   Home, Videos, Shorts, Live, Playlists) open with bt_channel_tab. The tab's videos: bt_page_list, with shelves on Home, sort chips on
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
/* The same without waiting, for a picture shown `width` pixels wide (0: as given): every picture in flight shares one
   HTTP/2 connection per site, as many at once as the server allows. A video's thumbnail comes as the smallest WebP at
   least that wide (320x180, 480x360, 640x480 or 1280x720; the two 4:3 sizes have black bars above and below a 16:9
   picture, cut off by showing it cropped to 16:9), else as given. cb is called once, on the core's network thread (keep it short), with the picture (failed 0; data valid during
   the call only) or an error text (failed 1); not at all once bt_image_cancel has returned for it. Returns the request's
   handle, or 0 if it could not start (bt_last_error; cb is not called). */
typedef void (*bt_image_cb)(void* user, int failed, const unsigned char* data, size_t size, const char* error);
unsigned long long bt_image_start(bt_core* c, const char* url, int width, bt_image_cb cb, void* user);
void bt_image_cancel(bt_core* c, unsigned long long handle);
/* Opens the connections to the picture sites now (an app at its start), so the first pictures need no handshake. */
void bt_preconnect(bt_core* c);
/* Gets ready to play before any video is chosen (an app when idle, e.g. after its first page): reads the current player
   version from a small script and has its code downloaded and prepared, so bt_resolve then skips fetching the video's
   page (about half a second). Kept for 6 hours. 0 on success. */
int bt_prepare_playback(bt_core* c);
void bt_free(void* p);

/* Signing in to a YouTube account (opt-in; logged out is the default). The TV app's way: show the code and the
   address from bt_signin_start, the person enters the code there in their own browser, and bt_signin_poll (every
   bt_signin_interval seconds) returns 0 once they have approved it. The account is then saved in the data directory
   (encrypted for the user on Windows) and every later call is made with it. bt_signin_poll: 0 signed in, 2 still
   waiting, 1 declined, expired or failed (bt_last_error). */
typedef struct bt_signin bt_signin;
int bt_signin_start(bt_core* c, bt_signin** out);
const char* bt_signin_code(const bt_signin* s);
const char* bt_signin_url(const bt_signin* s);
int bt_signin_interval(const bt_signin* s);
int bt_signin_poll(bt_core* c, bt_signin* s);
void bt_signin_free(bt_signin* s);
/* 1 when an account is saved. */
int bt_signed_in(bt_core* c);
/* The account's name, handle and picture URL (asks YouTube). The strings stay valid until the next account call. */
int bt_account_info(bt_core* c, const char** name, const char** handle, const char** photo);
/* Revokes the account's token at Google and deletes the saved account; later calls are logged out again. */
int bt_signout(bt_core* c);
/* How the saved sign-ins (this one and the web sign-in) are kept: 0 none saved, 1 in files only their owner can read,
   2 encrypted for the user (always so on Windows; on macOS and Linux with a key in the keychain or keyring, if chosen). A
   new sign-in is kept like the other one; the first one there as 1. */
int bt_signin_storage(bt_core* c);
/* macOS and Linux: changes it for both, 1 encrypted, 0 not. The system may ask the person. 0 done, 1 failed (bt_last_error), as it was. */
int bt_set_signin_storage(bt_core* c, int encrypted);
/* Whether the account has a YouTube channel (known after bt_account_info): without one, YouTube refuses to create
   playlists. */
int bt_account_has_channel(bt_core* c);

/* Web sign-in (opt-in, Windows and macOS): opens the person's own Chromium browser (Chrome, Edge, Brave or Vivaldi; the
   default one when it is among them) in an empty profile of its own on Google's sign-in page, where the person signs
   in themselves. Once YouTube shows them signed in, its cookies are read over the browser's DevTools pipe (no
   network port), the browser is closed and its profile removed. The cookies are saved in the data directory
   (encrypted for the user) and the web client's lists (the home page with its chips, search, watch pages) are then
   asked for signed in, as youtube.com asks for them. Blocks until the person closes the browser window (up to 20
   minutes); progress goes to the log. On macOS and Linux the window is also closed from here, some seconds after the browser has
   written a finished sign-in to its files (which it does every 10 to 30 s), or on bt_web_signin_end.
   0 signed in, 1 failed (bt_last_error). */
int bt_web_signin(bt_core* c);
/* From another thread while bt_web_signin blocks (macOS and Linux; on Windows it does nothing): read 1, the person says they are
   signed in: close the window and read the session now; read 0, give up: close the window and save nothing. */
void bt_web_signin_end(bt_core* c, int read);
/* 1 while the window is closed and the session is being read (macOS; elsewhere always 0). */
int bt_web_signin_reading(bt_core* c);
/* Renews the web session's short-lived cookies now, as youtube.com does in the background (accounts.youtube.com
   RotateCookies). The lists do this by themselves once a day and when YouTube answers as if signed out; this is for
   checking it. 0 renewed, 1 failed (bt_last_error). */
int bt_web_renew(bt_core* c);
/* The person accepts YouTube's cookies, which their web sign-in has no yes for: an empty home page then says so with
   bt_list_field "cookies" ("none", "undecided", "rejected", "unknown"). Kept with the sign-in; load the page again. */
int bt_web_allow_cookies(bt_core* c);
/* 1 when a web session is saved. */
int bt_web_signed_in(bt_core* c);
/* Deletes the saved web session (Google keeps it valid until it expires or is signed out at myaccount.google.com). */
int bt_web_signout(bt_core* c);

#ifdef __cplusplus
}
#endif
#endif
