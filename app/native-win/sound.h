// The player's sound output: Windows' shared mode (WASAPI), on the default device, wherever that moves. It says at which time
// of the video the listener is, which is what the player's clock keeps to; without a device the clock goes on by itself,
// and the sound joins it again when there is one.
#pragma once
#include <functional>
#include <memory>
#include <vector>

struct SoundPiece { double at = 0; int rate = 0, channels = 0; std::vector<float> samples; int frames() const { return channels ? int(samples.size()) / channels : 0; } };

class SoundOut {
 public:
  // On the output's own thread, never with a lock of its held:
  std::function<double(double t)> clock;              // where the player will be at t (seconds of the performance counter)
  std::function<void(double t, double media, double speed)> heard;   // at t, `media` is heard, at that speed
  std::function<void()> low;                          // it has little left
  SoundOut();
  ~SoundOut();
  void start();                       // once the three are set
  // Any thread.
  void push(SoundPiece p);            // in order, without gaps but for those of the file
  double held() const;                // seconds pushed and not yet given to Windows
  void clear();                       // another position or file: what was pushed is forgotten, at once
  void run(bool on);
  void setVolume(double gain, bool muted);
  void setSpeed(double speed);        // its pitch stays; what Windows already has is played out as it is
  void changeDevice();                // tests: as if the default device had changed
  void loseDevice(bool on);           // tests: there is none
  struct Stats { int opened = 0; double buffer = 0; bool device = false; };
  Stats stats() const;
 private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
