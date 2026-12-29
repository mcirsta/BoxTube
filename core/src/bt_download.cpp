// Saving a video to a file: its video and audio formats are downloaded side by side (bt_fetch, in ranges) into two
// part files next to the target, then joined into one file by FFmpeg's stream copy (no re-encoding; the container
// comes from the target's extension); a .mp3 target has the audio re-encoded (Windows' MP3 encoder, elsewhere LAME, through FFmpeg).
// FFmpeg: the small build for downloads (scripts/build-ffmpeg-dl-win.cmd, build-deps-mac.sh).
#include "boxtube.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#endif
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libswresample/swresample.h>
}

namespace {

thread_local std::string t_dlErr;   // bt_download's own error (bt_last_error covers the core's)

#ifdef _WIN32
std::wstring wide(const std::string& s) {
  std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], (int)w.size());
  w.resize(w.size() ? w.size() - 1 : 0);
  return w;
}
FILE* openFile(const std::string& path, const char* mode) { return _wfopen(wide(path).c_str(), wide(mode).c_str()); }
int seekFile(FILE* f, long long at) { return _fseeki64(f, at, SEEK_SET); }
void removeFile(const std::string& path) { _wremove(wide(path).c_str()); }
#else
FILE* openFile(const std::string& path, const char* mode) { return fopen(path.c_str(), mode); }
int seekFile(FILE* f, long long at) { return fseeko(f, (off_t)at, SEEK_SET); }
void removeFile(const std::string& path) { remove(path.c_str()); }
#endif

bool has(const char* s, const char* part) { return s && strstr(s, part) != nullptr; }

// One format into a file, in ranges; stops early when cancel is set.
struct Part {
  bt_core* c; const bt_video* v; const bt_format* f; std::string path;
  std::atomic<long long> done{0}; std::atomic<bool>* cancel; std::string err;
  void run() {
    FILE* out = openFile(path, "wb");
    if (!out) { err = "cannot write " + path; return; }
    const long long chunk = 8LL << 20, size = f->content_length;
    for (long long off = 0; !*cancel && (size <= 0 || off < size);) {
      const long long len = size > 0 && size - off < chunk ? size - off : chunk;
      long long got = 0; int status = 0;
      struct Sink { FILE* out; Part* p; } sink{out, this};
      const int rc = bt_fetch(c, v, f, off, len, [](void* u, const unsigned char* d, size_t n) -> int {
        Sink* s = (Sink*)u;
        if (fwrite(d, 1, n, s->out) != n) return 1;
        s->p->done += (long long)n;
        return *s->p->cancel ? 1 : 0;
      }, &sink, &got, &status);
      if (*cancel) break;
      if (rc && !(size <= 0 && status == 416)) { err = bt_last_error(c); break; }   // 416: past the end of an unsized format
      off += got;
      if (got < len) { if (size > 0 && off < size) err = "the download stopped early"; break; }
    }
    if (fclose(out) != 0 && err.empty()) err = "cannot write " + path;
  }
};

// Both formats over one SABR session (report/plan-sabr.md, step 3): each byte goes into its part file at its offset.
// The server sends each track in order; a gap would be an error. Bytes of the session's audio when only the video is
// wanted are dropped (the session needs an audio track).
struct SabrParts {
  bt_core* c; const bt_video* v; const bt_format* video; const bt_format* audio;   // the session's tracks
  Part* part[2] = {nullptr, nullptr};   // 0 audio, 1 video: the files wanted
  std::atomic<bool>* cancel;
  void run() {
    FILE* out[2] = {nullptr, nullptr};
    long long end[2] = {0, 0};   // written without a gap up to here
    std::string err;
    for (int k = 0; k < 2 && err.empty(); k++) if (part[k] && !(out[k] = openFile(part[k]->path, "wb"))) err = "cannot write " + part[k]->path;
    struct Ctx { SabrParts* s; FILE** out; long long* end; std::string* err; } ctx{this, out, end, &err};
    const double secs = atof(bt_video_field(v, "length_seconds"));
    if (err.empty()) {
      const int rc = bt_sabr_fetch(c, v, video, audio, 0, (int)(secs / 5) + 50, [](void* u, const bt_format* f, long long at, const unsigned char* d, size_t n) -> int {
        Ctx* x = (Ctx*)u;
        const int k = f == x->s->audio ? 0 : 1;
        if (!x->out[k]) return *x->s->cancel ? 1 : 0;
        if (at > x->end[k]) { *x->err = "SABR left a gap in itag " + std::to_string(f->itag); return 1; }
        if (seekFile(x->out[k], at) || fwrite(d, 1, n, x->out[k]) != n) { *x->err = "cannot write " + x->s->part[k]->path; return 1; }
        if (at + (long long)n > x->end[k]) x->end[k] = at + (long long)n;
        x->s->part[k]->done = x->end[k];
        return *x->s->cancel ? 1 : 0;
      }, &ctx);
      if (rc && err.empty() && !*cancel) err = bt_last_error(c);
    }
    for (int k = 0; k < 2; k++) if (out[k] && fclose(out[k]) != 0 && err.empty()) err = "cannot write " + part[k]->path;
    for (int k = 0; k < 2 && err.empty() && !*cancel; k++) if (part[k] && end[k] != part[k]->f->content_length) err = "the download stopped early";
    for (Part* p : part) if (p) p->err = err;   // every part ends with the session
  }
};

std::string avErr(int e) { char b[128]; av_strerror(e, b, sizeof b); return b; }

// The part files (one stream each) into one file; the container from out's extension.
std::string join(const std::vector<std::string>& ins, const std::string& out) {
  std::vector<AVFormatContext*> ic(ins.size(), nullptr);
  AVFormatContext* oc = nullptr;
  std::vector<AVPacket*> next(ins.size(), nullptr);
  std::string err;
  auto fail = [&](const std::string& e) { if (err.empty()) err = e; };
  int e = avformat_alloc_output_context2(&oc, nullptr, nullptr, out.c_str());
  if (e < 0 || !oc) fail("no container for " + out + ": " + avErr(e));
  for (size_t i = 0; err.empty() && i < ins.size(); i++) {
    if ((e = avformat_open_input(&ic[i], ins[i].c_str(), nullptr, nullptr)) < 0) { fail("cannot read a downloaded part: " + avErr(e)); break; }
    if (ic[i]->nb_streams < 1) { fail("a downloaded part holds no stream"); break; }
    AVStream* st = avformat_new_stream(oc, nullptr);
    avcodec_parameters_copy(st->codecpar, ic[i]->streams[0]->codecpar);
    st->codecpar->codec_tag = 0;   // the output container picks its own
    st->time_base = ic[i]->streams[0]->time_base;
    next[i] = av_packet_alloc();
  }
  if (err.empty() && !(oc->oformat->flags & AVFMT_NOFILE) && (e = avio_open(&oc->pb, out.c_str(), AVIO_FLAG_WRITE)) < 0) fail("cannot write " + out + ": " + avErr(e));
  AVDictionary* opts = nullptr;
  if (err.empty()) {
    av_dict_set(&opts, "movflags", "+faststart", 0);   // MP4: the index first, so players start at once
    if ((e = avformat_write_header(oc, &opts)) < 0) fail("cannot write " + out + ": " + avErr(e));
    av_dict_free(&opts);
  }
  if (err.empty()) {
    // Interleave by time: always write the earliest packet still waiting.
    std::vector<bool> have(ins.size(), false), ended(ins.size(), false);
    for (;;) {
      for (size_t i = 0; i < ins.size(); i++)
        while (!have[i] && !ended[i]) {
          if (av_read_frame(ic[i], next[i]) < 0) { ended[i] = true; break; }
          if (next[i]->stream_index == 0) have[i] = true; else av_packet_unref(next[i]);
        }
      int pick = -1;
      for (size_t i = 0; i < ins.size(); i++) {
        if (!have[i]) continue;
        if (pick < 0) { pick = (int)i; continue; }
        const int64_t a = next[i]->dts != AV_NOPTS_VALUE ? next[i]->dts : next[i]->pts, b = next[pick]->dts != AV_NOPTS_VALUE ? next[pick]->dts : next[pick]->pts;
        if (av_compare_ts(a, ic[i]->streams[0]->time_base, b, ic[pick]->streams[0]->time_base) < 0) pick = (int)i;
      }
      if (pick < 0) break;
      AVPacket* p = next[pick];
      av_packet_rescale_ts(p, ic[pick]->streams[0]->time_base, oc->streams[pick]->time_base);
      p->stream_index = pick; p->pos = -1;
      have[pick] = false;
      if ((e = av_interleaved_write_frame(oc, p)) < 0) { fail("cannot write " + out + ": " + avErr(e)); break; }
    }
    if (err.empty() && (e = av_write_trailer(oc)) < 0) fail("cannot finish " + out + ": " + avErr(e));
  }
  for (auto*& p : next) av_packet_free(&p);
  for (auto*& c : ic) if (c) avformat_close_input(&c);
  if (oc) { if (oc->pb && !(oc->oformat->flags & AVFMT_NOFILE)) avio_closep(&oc->pb); avformat_free_context(oc); }
  if (!err.empty()) removeFile(out);
  return err;
}

// The audio part into MP3 at 192 kbps: FFmpeg decodes it (AAC or Opus), converts the samples to what the encoder
// takes and encodes them (mp3_mf: Windows' Media Foundation encoder, elsewhere LAME; FFmpeg has no MP3 encoder of its own).
std::string toMp3(const std::string& in, const std::string& out) {
  AVFormatContext *ic = nullptr, *oc = nullptr;
  AVCodecContext *dec = nullptr, *enc = nullptr;
  SwrContext* swr = nullptr;
  AVAudioFifo* fifo = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVFrame *frame = av_frame_alloc(), *outFrame = av_frame_alloc();
  std::string err;
  int64_t pts = 0;
  int e = 0;
#ifdef _WIN32
  const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));   // Media Foundation is COM
#endif
  // Encode what the fifo holds in the encoder's frame size (all of it at the end), and write the packets out.
  auto drain = [&](bool all) -> bool {
    const int size = enc->frame_size > 0 ? enc->frame_size : 1152;
    while (av_audio_fifo_size(fifo) >= size || (all && av_audio_fifo_size(fifo) > 0)) {
      av_frame_unref(outFrame);
      outFrame->nb_samples = std::min(size, av_audio_fifo_size(fifo));
      outFrame->format = enc->sample_fmt; outFrame->sample_rate = enc->sample_rate;
      av_channel_layout_copy(&outFrame->ch_layout, &enc->ch_layout);
      if (av_frame_get_buffer(outFrame, 0) < 0) { err = "out of memory"; return false; }
      av_audio_fifo_read(fifo, (void**)outFrame->data, outFrame->nb_samples);
      outFrame->pts = pts; pts += outFrame->nb_samples;
      if ((e = avcodec_send_frame(enc, outFrame)) < 0) { err = "MP3 encoder: " + avErr(e); return false; }
      while (avcodec_receive_packet(enc, pkt) >= 0) {
        av_packet_rescale_ts(pkt, enc->time_base, oc->streams[0]->time_base);
        pkt->stream_index = 0;
        if ((e = av_interleaved_write_frame(oc, pkt)) < 0) { err = "cannot write " + out + ": " + avErr(e); return false; }
      }
    }
    return true;
  };
  // Decoded samples into the encoder's format, into the fifo.
  auto take = [&](AVFrame* f) -> bool {
    uint8_t** buf = nullptr;
    const int room = (int)swr_get_out_samples(swr, f ? f->nb_samples : 0);
    if (room <= 0) return true;
    if (av_samples_alloc_array_and_samples(&buf, nullptr, enc->ch_layout.nb_channels, room, enc->sample_fmt, 0) < 0) { err = "out of memory"; return false; }
    const int n = swr_convert(swr, buf, room, f ? (const uint8_t**)f->extended_data : nullptr, f ? f->nb_samples : 0);
    if (n > 0) av_audio_fifo_write(fifo, (void**)buf, n);
    av_freep(&buf[0]); av_freep(&buf);
    return n >= 0 && drain(false);
  };
  do {
    if ((e = avformat_open_input(&ic, in.c_str(), nullptr, nullptr)) < 0) { err = "cannot read the downloaded audio: " + avErr(e); break; }
    if (ic->nb_streams < 1) { err = "the downloaded audio holds no stream"; break; }
    const AVCodec* dc = avcodec_find_decoder(ic->streams[0]->codecpar->codec_id);
#ifdef _WIN32
    const AVCodec* ec = avcodec_find_encoder_by_name("mp3_mf");
#else
    const AVCodec* ec = avcodec_find_encoder_by_name("libmp3lame");
#endif
    if (!dc || !ec) { err = !dc ? "no decoder for the audio" : "no MP3 encoder"; break; }
    dec = avcodec_alloc_context3(dc);
    avcodec_parameters_to_context(dec, ic->streams[0]->codecpar);
    dec->pkt_timebase = ic->streams[0]->time_base;
    if ((e = avcodec_open2(dec, dc, nullptr)) < 0) { err = "audio decoder: " + avErr(e); break; }
    enc = avcodec_alloc_context3(ec);
    enc->sample_rate = dec->sample_rate == 44100 || dec->sample_rate == 32000 ? dec->sample_rate : 48000;
    av_channel_layout_default(&enc->ch_layout, dec->ch_layout.nb_channels >= 2 ? 2 : 1);
    const void* fmts = nullptr; int nfmts = 0;
    avcodec_get_supported_config(enc, ec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &fmts, &nfmts);
    enc->sample_fmt = fmts && nfmts > 0 ? ((const AVSampleFormat*)fmts)[0] : AV_SAMPLE_FMT_S16;
    enc->bit_rate = 192000;
    enc->time_base = {1, enc->sample_rate};
    if ((e = avcodec_open2(enc, ec, nullptr)) < 0) { err = "MP3 encoder: " + avErr(e); break; }
    if ((e = swr_alloc_set_opts2(&swr, &enc->ch_layout, enc->sample_fmt, enc->sample_rate, &dec->ch_layout, dec->sample_fmt, dec->sample_rate, 0, nullptr)) < 0 || swr_init(swr) < 0) { err = "sample conversion: " + avErr(e); break; }
    fifo = av_audio_fifo_alloc(enc->sample_fmt, enc->ch_layout.nb_channels, 4096);
    if ((e = avformat_alloc_output_context2(&oc, nullptr, "mp3", out.c_str())) < 0) { err = "no MP3 container: " + avErr(e); break; }
    AVStream* st = avformat_new_stream(oc, nullptr);
    avcodec_parameters_from_context(st->codecpar, enc);
    st->time_base = enc->time_base;
    if ((e = avio_open(&oc->pb, out.c_str(), AVIO_FLAG_WRITE)) < 0) { err = "cannot write " + out + ": " + avErr(e); break; }
    if ((e = avformat_write_header(oc, nullptr)) < 0) { err = "cannot write " + out + ": " + avErr(e); break; }
    while (err.empty() && av_read_frame(ic, pkt) >= 0) {
      if (pkt->stream_index == 0 && avcodec_send_packet(dec, pkt) >= 0)
        while (err.empty() && avcodec_receive_frame(dec, frame) >= 0) { take(frame); av_frame_unref(frame); }
      av_packet_unref(pkt);
    }
    if (!err.empty()) break;
    avcodec_send_packet(dec, nullptr);   // the decoder's last samples, the converter's, then the encoder's
    while (err.empty() && avcodec_receive_frame(dec, frame) >= 0) { take(frame); av_frame_unref(frame); }
    if (err.empty()) take(nullptr);
    if (err.empty()) drain(true);
    if (!err.empty()) break;
    avcodec_send_frame(enc, nullptr);
    while (avcodec_receive_packet(enc, pkt) >= 0) {
      av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
      pkt->stream_index = 0;
      if ((e = av_interleaved_write_frame(oc, pkt)) < 0) { err = "cannot write " + out + ": " + avErr(e); break; }
    }
    if (err.empty() && (e = av_write_trailer(oc)) < 0) err = "cannot finish " + out + ": " + avErr(e);
  } while (false);
  av_packet_free(&pkt); av_frame_free(&frame); av_frame_free(&outFrame);
  if (fifo) av_audio_fifo_free(fifo);
  swr_free(&swr);
  avcodec_free_context(&dec); avcodec_free_context(&enc);
  if (ic) avformat_close_input(&ic);
  if (oc) { if (oc->pb) avio_closep(&oc->pb); avformat_free_context(oc); }
#ifdef _WIN32
  if (com) CoUninitialize();
#endif
  if (!err.empty()) removeFile(out);
  return err;
}

bool endsWith(const std::string& s, const char* tail) { const size_t n = strlen(tail); return s.size() >= n && s.compare(s.size() - n, n, tail) == 0; }

}  // namespace

// H.264 into MP4, the file nearly every player and device takes; VP9 and AV1 into MKV, which the players that decode
// them all read. The audio alone: AAC as M4A, Opus as .opus (Ogg).
extern "C" const char* bt_download_ext(const bt_format* video, const bt_format* audio) {
  if (video) return has(video->codecs, "avc1") ? "mp4" : "mkv";
  return audio && has(audio->codecs, "opus") ? "opus" : "m4a";
}

extern "C" const char* bt_download_error(void) { return t_dlErr.c_str(); }

extern "C" int bt_download(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio, const char* path,
                           bt_progress_cb progress, void* user) {
  t_dlErr.clear();
  if (!c || !v || !path || !*path || (!video && !audio)) { t_dlErr = "nothing to download"; return 1; }
  std::atomic<bool> cancel{false};
  std::vector<Part*> parts;
  const std::string target = path;
  if (video) parts.push_back(new Part{c, v, video, target + ".v.part", {0}, &cancel, {}});
  if (audio) parts.push_back(new Part{c, v, audio, target + ".a.part", {0}, &cancel, {}});
  long long total = 0;
  for (Part* p : parts) total += p->f->content_length;
  // Over SABR when the formats have no addresses of their own (or the switch says so); the session needs an audio
  // track, so a video alone takes the smallest separate audio format along (its bytes are dropped).
  const bt_format* sessionAudio = audio;
  for (int i = 0; !audio && video && i < bt_video_format_count(v); i++) {
    const bt_format* f = bt_video_format(v, i);
    if (has(f->mime, "audio") && bt_use_sabr(v, nullptr, f, 1) && (!sessionAudio || f->content_length < sessionAudio->content_length)) sessionAudio = f;
  }
  SabrParts sabr{c, v, video, sessionAudio, {nullptr, nullptr}, &cancel};
  const bool overSabr = sessionAudio && bt_use_sabr(v, video, sessionAudio, bt_sabr_forced(c));
  if (overSabr) { for (Part* p : parts) sabr.part[p->f == video ? 1 : 0] = p; }
  std::vector<std::thread> threads;
  if (overSabr) threads.emplace_back([&sabr] { sabr.run(); });
  else for (Part* p : parts) threads.emplace_back([p] { p->run(); });
  // Progress from this thread while the parts download; a non-zero answer cancels.
  for (bool running = true; running;) {
    running = false;
    for (Part* p : parts) if (p->err.empty() && !cancel && (p->f->content_length <= 0 || p->done < p->f->content_length)) running = true;
    long long done = 0;
    for (Part* p : parts) done += p->done;
    if (progress && progress(user, done, total)) cancel = true;
    if (cancel) break;
    if (running) std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  for (auto& t : threads) t.join();
  std::vector<std::string> files;
  for (Part* p : parts) { if (t_dlErr.empty() && !p->err.empty()) t_dlErr = p->err; files.push_back(p->path); }
  if (cancel && t_dlErr.empty()) t_dlErr = "cancelled";
  if (t_dlErr.empty()) t_dlErr = !video && endsWith(target, ".mp3") ? toMp3(files[0], target) : join(files, target);
  for (Part* p : parts) { removeFile(p->path); delete p; }
  return t_dlErr.empty() ? 0 : 1;
}
