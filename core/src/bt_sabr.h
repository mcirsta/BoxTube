// SABR (server ABR, report/plan-sabr.md): YouTube's streaming protocol. The client POSTs a protobuf request (formats,
// playback time, what it has buffered, PO token); the answer is a stream of UMP parts: media with headers saying which
// bytes of the original file they are, and control messages (next-request policy, redirects, errors, token status).
//
// RAM and CPU: nothing here keeps media. The UMP parser runs on curl's buffers as they arrive; control parts (a few
// hundred bytes) are copied to be decoded, media bytes are handed to the sink straight from the network buffer with
// their offset in the file. A session is a few kilobytes.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sabr {

// ---- protobuf: writer, and a reader over a view (no copies)
struct PbWriter {
  std::string out;
  void varint(uint64_t v);
  void tag(int field, int wire) { varint((uint64_t)field << 3 | (uint64_t)wire); }
  void i64(int field, int64_t v) { tag(field, 0); varint((uint64_t)v); }
  void bytes(int field, const void* p, size_t n);
  void str(int field, const std::string& s) { bytes(field, s.data(), s.size()); }
  void msg(int field, const PbWriter& m) { bytes(field, m.out.data(), m.out.size()); }
};
struct PbReader {
  const unsigned char* p; const unsigned char* end;
  PbReader(const void* data, size_t n) : p((const unsigned char*)data), end(p + n) {}
  // The next field: number, wire type, its varint (wire 0) or its bytes (wire 2). False at the end or on bad input.
  bool next(int& field, int& wire, uint64_t& value, const unsigned char*& data, size_t& len);
};

struct Format {                 // one track of the session
  int itag = 0;
  std::string lmt, xtags;       // last-modified (decimal), xtags: identify the format to the server
  long long size = 0;           // bytes of the whole file
  int height = 0;               // 0 for audio
};
struct Client { int id = 0; std::string version, osName, osVersion, deviceMake, deviceModel, userAgent; };

// A media segment of one track, as its MEDIA_HEADER says. Offsets are in the original file.
struct Segment { int track = 0; bool init = false; int seq = 0; long long startMs = 0, durationMs = 0, offset = 0, length = 0; };

// Where the media goes, called on the thread of Session::request, in file order within each segment.
struct Sink {
  virtual ~Sink() = default;
  virtual bool begin(const Segment&) { return true; }                       // false: skip this segment's bytes
  virtual bool data(const Segment&, long long offset, const unsigned char*, size_t) = 0;   // false: stop the request
  virtual bool stop() { return false; }                                     // asked while the request runs: true ends it
  virtual void end(const Segment&, bool complete) {}                        // complete: every byte it announced came
};

struct Answer {
  int http = 0;
  int protection = 0;           // StreamProtectionStatus: 1 OK, 2 attestation pending, 3 attestation required, 0 none
  long long backoffMs = 0;      // wait this long before the next request
  long long mediaBytes = 0, segments = 0, foreignBytes = 0;   // foreign: of formats not asked for (skipped)
  bool redirected = false, reload = false, stopped = false;
  std::string error;            // transport, HTTP, SABR_ERROR, protocol (wrong format, range outside the file)
};

class Session {
 public:
  // url: the SABR address (n solved); config: videoPlaybackUstreamerConfig (raw bytes); poToken: raw bytes ("" none).
  // tracks: the audio track first, then the video track if any (what the server is asked for, nothing else).
  Session(std::string url, std::string config, Client client, std::string poToken, std::vector<Format> tracks, std::string caFile);
  // One request at the playback time; media to sink as it arrives. Follows a redirect itself (next request).
  Answer request(long long playerTimeMs, Sink& sink);
  // A jump: the next request reports nothing buffered, so the server starts again at its time; init: send the init
  // segments again too.
  void seek(bool init = false);
  // Where a track's buffered run ends (ms); false if nothing is buffered since the last seek.
  bool rangeEnd(int track, long long& endMs) const;
  // The end of what is buffered contiguously, over all tracks (where playback can go on to); -1 before any media.
  long long bufferedEndMs() const;
  bool finished() const;        // every track has its last segment (the end of the video)
  const std::vector<Format>& tracks() const { return tracks_; }
  void setPoToken(std::string t) { pot_ = std::move(t); }
  bool hasPoToken() const { return !pot_.empty(); }

 private:
  struct Range { bool any = false; long long startMs = 0, durationMs = 0; int startSeq = 0, endSeq = 0, lastSeq = -1; bool initialized = false; };
  struct Context { int type = 0; std::string value; bool send = false; };
  std::string body(long long playerTimeMs) const;
  int trackOf(int itag) const;
  std::string url_, config_, pot_, cookie_, caFile_;
  Client client_;
  std::vector<Format> tracks_;
  std::vector<Range> ranges_;
  std::vector<Context> contexts_;
  long long rn_ = 0;
};

// The index of a track (MP4 sidx, WebM Cues), from its init segment: where each segment starts in the file and at
// what time. Sorted by offset; false if there is none.
struct Cue { long long offset = 0, ms = 0; };
bool readIndex(const unsigned char* p, size_t n, std::vector<Cue>& out);

// base64 and base64url, padded or not, to bytes ("" on bad input).
std::string base64Decode(const std::string& s);

}  // namespace sabr
