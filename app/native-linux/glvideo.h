// The player's OpenGL ES side: contexts of its own (Qt's are left alone), pictures brought to the card, and one shader that
// turns them into RGB and scales them, straight into what is shown. The counterpart of app/native-win/d3d11video.h.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "../player/videodecoder.h"
struct wl_display; struct wl_surface; struct wl_egl_window;

// A picture on the card: planes of its own, filled from memory, or the decoder's (VA-API), seen as textures.
struct CardPicture {
  Picture picture;                                  // times, size, colours; the decoder's surface is held through it
  unsigned plane[3] = {}; int views = 0;            // textures; 2: Y and UV, the decoder's; 3: Y, U and V
  int width = 0, height = 0, bits = 0;              // of the planes, for using them again
  mutable void* filled = nullptr;                   // a fence: the card has them
};

class GLVideo {
 public:
  ~GLVideo();
  bool open(wl_display* display, std::string& err);   // the showing thread, whose context is then current
  const HardwareDecoding* hardware() const { return m_hw.device ? &m_hw : nullptr; }
  // The decoder's thread.
  bool enter();                                     // before bring: its context
  static void leave();                              // either thread, before it ends or lets go of this
  std::shared_ptr<CardPicture> bring(Picture p);
  // The showing thread. The window on that surface, 10 bits a colour or 8; null: none. (Its first picture has the size given here.)
  bool target(wl_surface* on, bool ten = false, int width = 16, int height = 16);
  // Shows it whole, as large as it fits, black around; null: black. peak: what is drawn is PQ in BT.2020, for a screen that
  // goes that bright (cd/m2); 0: an ordinary one, to which an HDR picture is fitted.
  void draw(int width, int height, const CardPicture* c, double peak = 0);
  bool swap();                                      // commits the surface; false: it could not
  bool lost();                                      // the driver has started again: all on the card is gone
  double drawMs() const { return m_ms; }            // the card's time for drawing one, lately (with BOXTUBE_ABR_LOG set)
  bool tenBit() const { return m_norm16; }

 private:
  std::shared_ptr<CardPicture> fresh(int w, int h, int bits, int views);
  std::shared_ptr<CardPicture> import(Picture p);
  void timing(bool begin);
  void* m_display = nullptr; void *m_shows = nullptr, *m_brings = nullptr;   // EGLDisplay, EGLContext
  wl_egl_window* m_window = nullptr; void* m_surface = nullptr;              // EGLSurface
  unsigned m_program = 0, m_array = 0; int m_at[17] = {}; bool m_norm16 = false, m_resets = false;
  HardwareDecoding m_hw; std::atomic<bool> m_lost{false};
  struct Pool { std::mutex lock; std::vector<std::unique_ptr<CardPicture>> free; };
  std::shared_ptr<Pool> m_pool = std::make_shared<Pool>();   // planes no longer shown; outlives this in the pictures still held
  struct Staging { unsigned buffer = 0; size_t size = 0; } m_staging[3]; int m_next = 0;   // decoder's thread
  unsigned m_queries[6] = {}; bool m_asked[6] = {}; int m_query = 0; bool m_timed = false; std::atomic<double> m_ms{0};
};

// What the card that shows the windows decodes (VA-API); looked up once. Any thread.
struct CardDecodes { bool h264 = false, vp9 = false, vp9Ten = false, av1 = false; };
CardDecodes cardDecodes(wl_display* display);
