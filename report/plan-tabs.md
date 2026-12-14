# Plan: tabs (2026-12-14)

Tabs as in a browser, in BoxTube's own look. A strip of tabs replaces the window's title bar. Each tab has an icon,
its page's name and ×, and a **+** after the last tab opens Home. Each tab has its own page, Back history and player.

## Decisions (with the user, 2026-12-14)

- A new tab opens Home.
- A click on a video opens it in the same tab. A middle-click or Ctrl+click opens it in a new tab behind the current
  one. A right-click on a thumbnail gives **Open in new tab**.
- A tab you leave pauses its video, which comes back where it was.
- Tabs reopen on start.
- Tab icons: the video's thumbnail, the channel's picture, or a small page icon.

## How

- **`BrowserTab.qml`** gets what `Main.qml` holds per window today: `page`, `history`, the lists, the watch, channel
  and playlist pages, the views and the navigation functions. It moves as it is, not rewritten.
- **`Main.qml` keeps the window:** placement, the header (the search bar acts on the current tab), the sidebar, and
  the tabs: a `Repeater` over a `ListModel` in a `StackLayout`. It must be a `ListModel`: a plain array would rebuild
  every tab when one is added or closed.
- **The window title** is the current tab's, for the taskbar and Alt+Tab.
- **Load when first shown.** A tab can exist as only what to load (a video and its time, a channel, a playlist, a
  search, an account list) plus a title and icon to show meanwhile. It loads when it is first shown. Background tabs
  (step 3) and restored tabs (step 4) both use this, so it is built once, in step 1.
- **Players and pages stay while the tab is open** (decided 2026-12-14, after trying the opposite). A tab makes
  its views when first shown, and its watch and Shorts views (each a whole mpv instance) when it first opens a video;
  none of them is released until the tab closes. Leaving a tab only pauses its player; coming back is instant and
  as it was left.
  - Tried first: releasing a hidden tab's views and player, and reopening the video paused at its time. Ten tabs then
    cost what one does (422 MB against 1,035 MB private), but coming back was slow and the app crashed once on a tab
    switch (an access violation in Qt delivering a queued call; not reproduced, cause not found).
  - Cost of keeping: about 80 MB of private memory for each open page, plus the player's buffer in a video tab.
  - Letting only the pictures of a hidden tab go saved nothing; letting their rounded-corner masks go too saved about
    30 MB a tab but the pictures did not come back. Not kept.
  - Closing a video tab frees its player (no crash under a debugger).
  - Later the same day the pictures' corners moved into the decoder (no mask or effect for each picture, and pictures
    no longer decoded 1.5 times too large on a scaled screen): ten tabs then take 441 MB private against 349 MB for
    one, about 10 MB a tab.
- **What this needs in the player:**
  - `open()` takes a start position and "paused" (today, Back to a watch page starts the video again from 0,
    playing);
  - the hardware-decoder probe runs once for the app, not once per player;
  - "is this text a link" stops depending on a loaded watch view (the search bar asks the player today).
- **The player's saved settings** (volume, speed, quality) need nothing: a recreated view reads them again.
- **Global state follows the current tab.** `Account` holds the like and subscription of one video and `Downloads`
  holds one video. Showing a tab sets both to its video again.
- **Signing in or out** reloads only the current tab. The others reload when shown, so ten tabs do not send ten
  requests at once.
- **Keys:** Ctrl+T, Ctrl+W, Ctrl+Tab and Ctrl+Shift+Tab, Ctrl+Shift+T (the last closed tab); middle-click closes a
  tab.
- Closing the last tab leaves a Home tab.

## Steps

0. **Try the title-bar flags first.** Done, 2026-12-14. On Windows 10, Qt 6.12.1 accepts `ExpandedClientAreaHint` and
   `NoTitleBarBackgroundHint` but ignores them: the system title bar is still drawn, and the safe area is 0 on every
   side. The user chose native handling with our own window buttons (step 2).
1. **Tabs working, under the title bar.**
   - Move the per-tab parts into `BrowserTab.qml`.
   - A plain tab strip with new, close, switch and the keys.
   - Load when first shown; the player rules above; global state following the current tab.

   Check:
   - Back in each tab, and closing tabs anywhere in the strip (the others must not reload);
   - a video tab left and shown again: paused, where it was;
   - the like button and download menu acting on the current tab's video;
   - RAM with ten tabs against one.
2. **The strip in the title bar, and its look.**
   - Native handling, as Chrome does it: a small native event filter in `main.cpp` answers `WM_NCCALCSIZE` (no system
     title bar, the frame, shadow and resize edges kept) and `WM_NCHITTEST` (empty strip space is the caption, so
     dragging, Aero Snap and double-click to maximise are the system's own).
   - Our own minimise, maximise/restore and close buttons at the right of the strip, in the Windows 10 style (grey on
     hover, red for close).
   - The look:
     - the current tab joined to the toolbar, with rounded top corners;
     - the others flat on a darker tint;
     - hover;
     - × on the current and hovered tabs;
     - tabs shrink evenly down to an icon and ×.

   Check: normal, maximised (nothing cut off at the screen's edges), full screen, snapping, resizing from every edge,
   both themes, a narrow window with many tabs, a screen scaled to 150 %.

   Built 2026-12-14 (`windowframe.cpp`, `TabStrip.qml`), on a screen scaled to 150 %:
   - the system title bar is gone, the strip is at the window's top with its own three buttons;
   - maximised, the content is exactly the work area (3840x2100), and the button restores;
   - the window keeps its place and size over two restarts (`WindowFrame.place`: Qt's own arithmetic still counts
     the title bar that is gone, so placing through Qt would grow the window each run).

   Checked by the user with the mouse, all passed: dragging by the strip, snapping, double-click to maximise,
   resizing from the top edge and corners, the buttons' hover colours, full screen and back, the dark theme.
3. **Open in new tab.** Middle-click, Ctrl+click and the right-click menu on cards and channel names. The new tab
   shows the card's title and thumbnail and loads when first shown. Check: each kind of card.

   Built 2026-12-14 (`NewTabOpener.qml`, shared by every card):
   - a middle-click or Ctrl+click on a card, or "Open in new tab" from its right-click menu, opens it behind the
     current tab, after the tabs opened before it; the menu also offers the card's channel; Ctrl+click on a channel
     name opens the channel;
   - the new tab shows the card's title and, for a video, its thumbnail, and loads when first shown.

   Checked with posted clicks: middle-click on two Home cards (order, titles, thumbnails), the menu on a Home card
   and on a related video, a new tab loading and playing when shown. One run opened two tabs more than asked,
   not explained and not repeated. Not checked: Ctrl+click, the channel entry, Shorts, playlist and search cards.
   - Cards show the hand pointer (seen by the user). It was hidden by two invisible mouse areas lying over the
     pages (the mouse "back" button's, over the whole window, and the wheel scrolling's): a MouseArea shows the
     arrow over its whole area unless its pointer is unset. Confirmed in a small test window.

4. **Reopen on start.** On closing, save each tab's "what to load" with its title and icon, and which tab was current.
   On start only the current tab loads. Check: several kinds of tabs; an account tab after signing out becomes Home.

   Built 2026-12-14 (`saveTabs` and `restoreTabs` in `Main.qml`, the `[tabs]` settings). A video comes back
   paused at its time; a tab's Back history is not kept; a link the app is started with opens in a tab of its own.

   Checked on the test profile: three video tabs (one played, one never shown, one of a playlist) came back in
   order with titles and icons, the first paused at 0:08; the playlist tab loaded when shown, paused at 0:06 with
   its playlist. Not checked: channel, playlist, search, Shorts and account tabs, a start with a link, signing out.

Not planned: tabs dragged out into new windows, reordering by drag, pinned tabs.
