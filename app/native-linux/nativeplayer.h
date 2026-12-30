// A player on Linux' own parts, as app/native-win/nativeplayer.h is on Windows': FFmpeg takes the files apart and decodes the
// sound, the card (VA-API) or the software decoders decode the picture (../player), OpenGL ES draws it into a Wayland surface
// that lies under Qt's (nativesurface.h), PipeWire plays the sound (sound.h), whose time the player's clock keeps to.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include "../player/reader.h"

struct wl_surface;

// What the pictures are shown on. Shared with the window it is put in (nativesurface.cpp): a surface goes after its place in a window.
struct VideoSurface {
  VideoSurface(); ~VideoSurface();
  wl_surface* surface = nullptr;
  struct Events; std::unique_ptr<Events> events;   // the player's
};

class NativePlayer {
 public:
  struct Stats {
    int width = 0, height = 0, decoded = 0, shown = 0, failed = 0, stalls = 0, soundGaps = 0;
    int late = 0;                      // pictures passed over: not there, or not drawn, in time (not those beyond what the screen can show)
    const char* codec = ""; bool hardware = false, hdr = false, glows = false;   // glows: shown as HDR, not fitted to an ordinary screen
    double drawMs = 0;                 // the card's time for one picture, without bringing it there (BOXTUBE_ABR_LOG)
    double bringMs = 0;                // the decoder thread's time to take one to the card
    double buffered = 0;               // seconds read beyond now (of the shorter of picture and sound)
    bool dry = false;                  // waiting for data, not for the decoder
    int queued = 0;                    // pictures ready
    double soundAhead = 0;             // seconds of sound ready
    double syncMs = 0, syncWorst = 0;  // how far the clock was from the sound: lately, and the most since the last start
    int corrected = 0;                 // times it was set right at once (more than 40 ms off)
    bool sound = false;                // there is an output for it
    int devices = 0;                   // times the graphics card was opened
    int64_t refreshes = 0;             // of the screen, while pictures were being shown: with as many pictures a second, `shown` keeps up with it
  };
  NativePlayer();
  ~NativePlayer();
  // Any thread but the player's own. Either source may be null. keepPicture: the last picture stays until the new one comes.
  void open(std::unique_ptr<ByteSource> video, std::unique_ptr<ByteSource> audio, double start = 0, bool paused = false, bool keepPicture = false);
  // A broadcast, picture and sound in one endless stream: from where it begins, no seeking, no steps, no length; paused, it goes
  // on later from the same place.
  void openLive(std::unique_ptr<ByteSource> both, bool paused = false);
  void close(bool keepPicture = false);
  bool isOpen() const;
  void setPaused(bool on);             // off at the end: from the beginning again
  void seek(double seconds);
  void step(int direction);            // a picture on (1) or back (-1); pauses
  void setVolume(double gain, bool muted);  // 0 to 1
  void setLoop(bool on);
  void setSpeed(double speed);         // 0.25 to 2, the sound's pitch kept; stays for the next file
  double position() const;
  double duration() const;
  bool paused() const;                 // also at the end
  bool waiting() const;                // opening, seeking, or run dry
  bool moving() const;                 // pictures are being shown one after another: the screen is to stay on
  bool started() const;                // something of this file has been shown
  bool ended() const;
  std::string error() const;
  Stats stats() const;
  std::function<void()> changed;       // any of the five above; on any thread. Set it before open
  bool software = false;               // tests: no hardware decoding, from the next open on
  void loseCard();                     // tests: as if the graphics driver had started again
  class SoundOut& sound();             // tests

  // For the surface.
  std::shared_ptr<VideoSurface> surface() const;   // null: no Wayland
  // width, height: in the screen's pixels; across, down: in the window's units. Not seen: nothing is drawn.
  void setArea(int width, int height, int across, int down, bool seen);
 private:
  void begin(double start, bool paused, bool keepPicture, std::function<void()> feeds);
  struct Impl;
  std::unique_ptr<Impl> d;
};
