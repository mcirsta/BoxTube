// What Apple's VP9 decoder is given, and which picture is shown when.
//
// VP9 has hidden frames: decoded, not shown, used by later ones, and sometimes shown later by a command that carries
// no picture (show_existing_frame). VideoToolbox gives a picture only for a visible frame, waits for ever for a hidden
// one sent alone, and refuses the command (seen on an Intel UHD 630, macOS 15.8). So here:
//  - a hidden frame goes in one packet with the visible one that follows (a superframe, as in the file);
//  - a hidden frame that may be shown later is sent as a visible one, so that its picture comes out and is kept;
//  - the frame after it would then be decoded differently (motion vectors are predicted from the last frame only if that
//    was visible), so an empty hidden frame that changes nothing goes before it;
//  - the command is answered from the pictures kept.
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

struct Vp9Frame {
  std::vector<uint8_t> data;
  bool showExisting = false, key = false, visible = false, intraOnly = false;
  int slot = 0;             // showExisting: the slot shown
  int refresh = 0;          // the slots it is stored in, a bit each
  int profile = 0, width = 0, height = 0;
  size_t headerBits = 0, headerBytes = 0;   // the uncompressed header
};

struct Vp9Step {
  std::vector<uint8_t> sample;   // to decode (one picture comes out); empty: show `slot`
  int slot = -1;
  int store = 0;                 // the slots the picture is kept in
  int forget = 0;                // slots that now hold a frame whose picture never came out
  bool show = true;
};

class Vp9Feed {
 public:
  // The frames of a packet, in order. False: not VP9 that can be read.
  bool split(const uint8_t* data, size_t size, std::vector<Vp9Frame>& out);
  // The steps for the next packet; `ahead`: those after it, as many as are known (a second or so is plenty).
  std::vector<Vp9Step> steps(const std::vector<Vp9Frame>& packet, const std::deque<std::vector<Vp9Frame>>& ahead);
  void reset();                  // after seeking: the next packet starts with a key frame
  bool convertAll = false;       // tests: every hidden frame as a visible one
  int converted = 0;

 private:
  bool parse(Vp9Frame& f);
  static std::vector<uint8_t> makeVisible(const Vp9Frame& f);
  static std::vector<uint8_t> emptyHidden(const Vp9Frame& after);
  std::vector<uint8_t> pack();
  int m_w[8] = {}, m_h[8] = {};
  std::vector<std::vector<uint8_t>> m_pending;   // hidden frames for the next visible one
  int m_pendingSlots = 0;
};
