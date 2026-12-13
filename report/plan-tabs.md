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
- **Players.** Every `WatchView` and `ShortsView` creates a whole mpv instance as soon as it exists, playing or not.
  So:
  - a tab creates its watch and Shorts views only when it first needs them, and releases them when the tab is left;
  - leaving a tab stops its player, and the tab keeps the video and its position;
  - coming back opens the video there again, paused.

  One mpv instance exists at a time, so ten tabs cost about what one does. The costs:
  - about a second to come back;
  - one more request to YouTube on coming back;
  - signed in, one more playback start in the watch history.

  Paused players instead would hold up to 80 MB each, and their stream addresses expire after a few hours.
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

0. **Try the title-bar flags first.** The user's machine runs Windows 10, the uncertain case. On an empty window, set
   Qt's `ExpandedClientAreaHint` and `NoTitleBarBackgroundHint` and see whether the system's window buttons, dragging
   and snapping survive. If not, ask the user before drawing our own buttons. The result decides the strip's design in
   step 2.
1. **Tabs working, under the title bar.**
   - Move the per-tab parts into `BrowserTab.qml`.
   - A plain tab strip with new, close, switch and the keys.
   - Load when first shown; the player rules above; global state following the current tab.

   Check:
   - Back in each tab, and closing tabs anywhere in the strip (the others must not reload);
   - a video coming back paused at its time;
   - the like button and download menu acting on the current tab's video;
   - RAM with ten tabs against one.
2. **The strip in the title bar, and its look.**
   - The flags from step 0 keep the system's own window buttons.
   - Empty strip space drags the window (`startSystemMove`); a double-click maximises.
   - The look:
     - the current tab joined to the toolbar, with rounded top corners;
     - the others flat on a darker tint;
     - hover;
     - × on the current and hovered tabs;
     - tabs shrink evenly down to an icon and ×.

   Check: normal, maximised, full screen, snapping, both themes, a narrow window with many tabs.
3. **Open in new tab.** Middle-click, Ctrl+click and the right-click menu on cards and channel names. The new tab
   shows the card's title and thumbnail and loads when first shown. Check: each kind of card.
4. **Reopen on start.** On closing, save each tab's "what to load" with its title and icon, and which tab was current.
   On start only the current tab loads. Check: several kinds of tabs; an account tab after signing out becomes Home.

Not planned: tabs dragged out into new windows, reordering by drag, pinned tabs.
