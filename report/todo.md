# To do

## Browser sign-in: what it still lacks (recorded 2026-12-14)

The browser sign-in (`web-account.bin`, the web client with youtube.com's cookies) does less than the TV sign-in
(`account.bin`, OAuth on the TVHTML5 client). Found while fixing the watch history (commit 6f7b997).

- **Playlists: add a video, remove it, create and delete a playlist.**
  Today these run only with the TV sign-in: `bt_video_playlists` and the `playlist_*` actions of `bt_account_act`
  go to `tv.js` (`bt_tv_saves`, `bt_tv_act`), `bt_web_act` in `web.js` knows only likes and subscriptions, and the
  "Add to playlist" button in `WatchView.qml` shows only with `Account.signedIn`.
  To do: the same actions through the web client, and the button shown for either sign-in.

- **Playing as the account.**
  Today a video is resolved signed in only with the TV sign-in (`bt_resolve`: `tv_samsung` with the account's
  token). With only the browser sign-in it is resolved logged out on `tv_simply`, so members-only, age-restricted
  and private videos do not play.
  To do: decide how a browser-signed-in account plays these. The WEB client's player answer needs a PO token and
  its own signature handling, so this is larger than the playlist actions.
