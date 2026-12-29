// A player on macOS's own parts: FFmpeg takes the files apart and decodes the sound; VideoToolbox decodes the picture
// (videodecoder.h, with software where it cannot), AVSampleBufferDisplayLayer shows it, AVSampleBufferAudioRenderer
// plays the sound and AVSampleBufferRenderSynchronizer is the clock of both. Call it on the main thread.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

struct ByteSource {   // read by one thread; cancel from any
  virtual ~ByteSource() = default;
  virtual int64_t read(void* buf, int64_t n) = 0;   // blocks; 0 at the end, -1 on error
  virtual int64_t seek(int64_t pos) = 0;
  virtual int64_t size() = 0;
  virtual void cancel() {}
};

class NativePlayer {
 public:
  struct Stats {
    int width = 0, height = 0, decoded = 0, shown = 0, keptHidden = 0, reshown = 0, failed = 0, stalls = 0, soundGaps = 0;
    const char* codec = ""; bool hardware = false, hdr = false;
    int switches = 0;                               // hardware decoding given up for software
    int64_t displayTotal = 0, displayDropped = 0;   // as the system counts them, since this player was made
    double displayDelay = 0;                        // seconds its pictures were shown late, added up
    int64_t late = 0;                               // pictures not decoded in time
    double videoAhead = 0, audioAhead = 0;          // seconds given to the system beyond now
    double buffered = 0;                            // seconds read beyond now (of the shorter of picture and sound)
    bool dry = false;                               // waiting for data, not for the decoder
  };
  NativePlayer();
  ~NativePlayer();
  void* layer() const;                      // CALayer*, black where there is no picture
  // Either source may be null. keepPicture: the last picture stays until the new one comes (another quality).
  void open(std::unique_ptr<ByteSource> video, std::unique_ptr<ByteSource> audio, double start = 0, bool paused = false, bool keepPicture = false);
  // A broadcast: picture and sound in one endless stream (MPEG-TS). From its beginning only, no seeking; its duration is 0.
  void openLive(std::unique_ptr<ByteSource> both, bool paused = false);
  void close(bool keepPicture = false);
  bool isOpen() const;
  void setPaused(bool on);
  void seek(double seconds);
  void step(int direction);                 // a picture on (1) or back (-1); pauses
  void setRate(double rate);
  void setVolume(double gain, bool muted);  // 0 to 1
  void setLoop(bool on);
  double position() const;
  double duration() const;
  bool paused() const;
  bool waiting() const;                     // opening, seeking, or run dry
  bool started() const;                     // something of this file has been shown
  bool ended() const;
  std::string error() const;
  Stats stats();
  std::function<void()> changed;            // any of the four above, or error; on the main thread
  bool software = false;                    // tests: no hardware decoding, from the next open on

 private:
  void begin(double start, bool paused);
  struct Impl;
  std::shared_ptr<Impl> d;
};
