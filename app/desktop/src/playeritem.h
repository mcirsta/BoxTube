// Video surface + player: resolves a video with the core, picks formats and plays them. What plays them is the system's
// own: our players on Windows (playeritem_win.cpp, app/native-win) and macOS (playeritem_mac.cpp, app/native-mac), libmpv on
// Linux (playeritem_mpv.cpp).
#pragma once
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <vector>
#include <memory>
#include <mutex>
#include <qqmlintegration.h>
#include "boxtube.h"
#include "formats.h"
#include "abr.h"

struct Playing;   // one resolved video and its chosen formats; shared with the open streams
struct NetStats;  // what the open media streams have downloaded; shared with them

class PlayerItem : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QString title READ title NOTIFY titleChanged)
  Q_PROPERTY(QString channel READ channel NOTIFY titleChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
  Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
  Q_PROPERTY(double position READ position NOTIFY positionChanged)
  Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
  Q_PROPERTY(QString streamInfo READ streamInfo NOTIFY streamInfoChanged)
  Q_PROPERTY(bool live READ live NOTIFY streamInfoChanged)                 // a live broadcast: no seeking, no duration
  Q_PROPERTY(bool audioOnly READ audioOnly NOTIFY streamInfoChanged)       // the sound alone (Quality: Audio only)
  Q_PROPERTY(QString thumbnail READ thumbnail NOTIFY streamInfoChanged)    // the video's picture, shown then
  // SponsorBlock (sponsorblock.h): the video's marked stretches shown on the seek bar ([{start, end, color}]), its
  // highlight (seconds; -1 none), and the label of the whole video ("Sponsor", ...; "" none).
  Q_PROPERTY(QVariantList sponsorMarks READ sponsorMarks NOTIFY sponsorChanged)
  Q_PROPERTY(double sponsorHighlight READ sponsorHighlight NOTIFY sponsorChanged)
  Q_PROPERTY(QString sponsorLabel READ sponsorLabel NOTIFY sponsorChanged)
  Q_PROPERTY(bool loop READ loop WRITE setLoop NOTIFY loopChanged)   // play the video again at its end (Shorts)
  // The settings menu. qualities: "Auto" then the heights this machine plays ("1080p60", ...); quality: the index
  // chosen (0 Auto, kept for later videos); playingQuality: what plays now. audioTracks: the languages of a video
  // YouTube has dubbed (empty otherwise). subtitles: the video's subtitle tracks; subtitle -1 when off (a language
  // chosen is taken again on later videos that have it). speed: 0.25 to 2.
  Q_PROPERTY(QStringList qualities READ qualities NOTIFY tracksChanged)
  Q_PROPERTY(int quality READ quality NOTIFY tracksChanged)
  Q_PROPERTY(QString playingQuality READ playingQuality NOTIFY tracksChanged)
  Q_PROPERTY(QStringList audioTracks READ audioTracks NOTIFY tracksChanged)
  Q_PROPERTY(int audioTrack READ audioTrack NOTIFY tracksChanged)
  Q_PROPERTY(QStringList subtitles READ subtitles NOTIFY tracksChanged)
  Q_PROPERTY(int subtitle READ subtitle NOTIFY tracksChanged)
  Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)
  // How far up subtitles keep clear of the bottom, as a share of the picture's height (the controls, while shown).
  Q_PROPERTY(double subtitleLift READ subtitleLift WRITE setSubtitleLift NOTIFY speedChanged)
  Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
  // The text to show now, where the player leaves subtitles to the page ("" with mpv, which draws its own).
  Q_PROPERTY(QString subtitleText READ subtitleText NOTIFY subtitleTextChanged)
  // Kept between runs (Main.qml's Settings): the quality chosen in the menu (a height; 0 Auto), the subtitle language
  // last chosen and whether subtitles are wanted on later videos.
  Q_PROPERTY(int preferredHeight READ preferredHeight WRITE setPreferredHeight NOTIFY tracksChanged)
  Q_PROPERTY(QString subtitleLanguage READ subtitleLanguage WRITE setSubtitleLanguage NOTIFY tracksChanged)
  Q_PROPERTY(bool subtitlesWanted READ subtitlesWanted WRITE setSubtitlesWanted NOTIFY tracksChanged)
  // HDR versions of videos that have them, when wanted and possible (hdrPossible); off, or not possible: the usual ones.
  // Until chosen, on where the screen can go brighter than white (else the system fits the brightness to the screen);
  // the setting "player/hdr", for every tab and Shorts, read again when a video starts.
  Q_PROPERTY(bool hdr READ hdr WRITE setHdr NOTIFY tracksChanged)
 public:
  explicit PlayerItem(QQuickItem* parent = nullptr);
  ~PlayerItem() override;

  QString title() const { return m_title; }
  QString channel() const { return m_channel; }
  QString status() const { return m_status; }
  bool busy() const { return m_busy; }
  bool paused() const { return m_paused; }
  double duration() const { return m_duration; }
  double position() const { return m_position; }
  double volume() const { return m_volume; }
  QString streamInfo() const { return m_streamInfo; }
  bool live() const { return m_live; }
  bool audioOnly() const { return m_audioOnly; }
  QString thumbnail() const { return m_thumbnail; }
  bool loop() const { return m_loop; }
  void setLoop(bool on);
  void setVolume(double v);
  QStringList qualities() const;
  int quality() const;
  QString playingQuality() const { return m_playingQuality; }
  QStringList audioTracks() const { QStringList l; for (auto& t : m_audio) l << t.second; return l; }
  int audioTrack() const { return m_audioIndex; }
  QStringList subtitles() const { return m_subNames; }
  int subtitle() const { return m_subIndex; }
  double speed() const { return m_speed; }
  void setSpeed(double s);
  double subtitleLift() const { return m_subLift; }
  void setSubtitleLift(double f);
  bool muted() const { return m_muted; }
  void setMuted(bool on);
  int preferredHeight() const { return m_wantHeight; }
  void setPreferredHeight(int h);
  QString subtitleLanguage() const { return m_subLang; }
  void setSubtitleLanguage(const QString& l) { if (l != m_subLang) { m_subLang = l; emit tracksChanged(); } }
  bool subtitlesWanted() const { return m_subOn; }
  void setSubtitlesWanted(bool on) { if (on != m_subOn) { m_subOn = on; emit tracksChanged(); } }
  bool hdr() const { return m_wantHdr < 0 ? screenGlows() : m_wantHdr > 0; }
  void setHdr(bool on);
  Q_INVOKABLE bool hdrPossible() const;   // this machine decodes HDR formats in hardware, for whatever screen
  Q_INVOKABLE void frameStep(int direction);   // one frame on (1) or back (-1); pauses
  Q_INVOKABLE void setQuality(int index);
  Q_INVOKABLE void setAudioTrack(int index);
  Q_INVOKABLE void setSubtitle(int index);
  // The CC button: off, or on in the language used last, else the system's, else the one spoken in the video.
  Q_INVOKABLE void toggleSubtitles();

  Q_INVOKABLE void open(const QString& linkOrId);
  Q_INVOKABLE void openAt(const QString& videoId, double seconds, bool paused);   // a tab coming back to its video
  Q_INVOKABLE void togglePause();
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE void undoSponsorSkip();   // back to the start of the stretch just skipped, which then plays
  Q_INVOKABLE void stop();
  // A YouTube address with a video in it (watch?v=, youtu.be/, /shorts/, /embed/, /live/); a bare id is not one.

  static bt_core* core();
  QString subtitleText() const { return m_subtitleText; }

 signals:
  void titleChanged(); void statusChanged(); void busyChanged(); void pausedChanged();
  void durationChanged(); void positionChanged(); void volumeChanged(); void streamInfoChanged();
  void loopChanged();
  void sponsorChanged();
  void sponsorSkipped(const QString& category);   // a stretch was skipped (its label); undoSponsorSkip goes back
  void tracksChanged(); void speedChanged(); void subtitleTextChanged();
  void ended();   // the video played to its end (not when looping)

 private slots:
  void onAbrTick();   // once a second: measure, and let Abr pick the quality (Auto)

 private:
  void setStatus(const QString& s) { if (s != m_status) { m_status = s; emit statusChanged(); } }
  void setBusy(bool b) { if (b != m_busy) { m_busy = b; emit busyChanged(); } }
  void play(std::shared_ptr<Playing> p, double start, bool same = false);   // same: another format of the video playing
  void reselect();          // the formats again after a quality or audio choice, from where it is
  void switchRung(int rung, const char* why);   // another quality of the video playing, from where it is
  std::vector<Rung> ladder(const bt_video* v) const;   // buildLadder, with HDR when it is on
  int capRung(const Playing& p) const;          // the lowest quality that fills the player at its size
  int pickRung(const Playing& p) const;         // what to start a video with: the one chosen, else Abr's
  void readTracks();        // the menu's lists for the video now playing
  // Viewing reports (bt_report_*), as YouTube's player sends them: they shape the home page.
  void reportProgress();
  void setSponsor(const QString& text, double length);   // bt_sponsor_segments's lines; "" clears
  void sponsorTick(double prev, double pos);    // skips or mutes as the position moves
  QVariantList sponsorMarks() const { return m_sponsorMarks; }
  double sponsorHighlight() const { return m_sponsorHighlight; }
  QString sponsorLabel() const { return m_sponsorLabel; }
  // Skip and mute stretches set to Skip, by start. skipping: just skipped, until the position is out of it;
  // kept: Undo brought it back, so it plays.
  struct Stretch { double start, end; QString category; bool mute; bool skipping = false, kept = false; };
  std::vector<Stretch> m_stretches;
  QVariantList m_sponsorMarks;
  double m_sponsorHighlight = -1;
  QString m_sponsorLabel;
  int m_lastSkipped = -1;
  bool m_sponsorMuted = false;
  bool m_openPaused = false;   // openAt: the video starts paused
  void load(const QString& id, double start);
  void reportStretch(bool paused, bool final);
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void geometryChange(const QRectF& now, const QRectF& before) override;
  void releaseResources() override;

  // The player underneath (playeritem_win.cpp, playeritem_mac.cpp or playeritem_mpv.cpp), with the constructor, the destructor and what the
  // page asks of it (togglePause, setSpeed, frameStep, ...).
  struct Backend;
  void init();              // the constructor's shared part (playeritem.cpp)
  void openStreams(std::shared_ptr<Playing> p, double start, bool same);
  void stopStreams();
  void seekTo(double seconds);
  void applyMute();         // the person's mute, or a SponsorBlock mute stretch
  void addSubtitle();       // m_subText to the player
  void removeSubtitle();
  void playerEvents();      // what the player reports: position, paused, waiting, ended, failed
  void measure();           // once a second, for Abr and the stream details

  QString m_subtitleText;

  std::unique_ptr<Backend> m_b;
  std::mutex m_lock;                    // m_current: mpv's stream threads read it too
  std::shared_ptr<Playing> m_current;
  int m_seq = 0, m_resolving = 0;
  DecodeCaps m_caps;
  Abr m_abr;
  QTimer m_abrTimer;
  std::shared_ptr<NetStats> m_net;
  // Adaptive quality's measurements, as the player reports them (mpv's are observed: reading them with mpv_get_property
  // would wait on the GUI thread while mpv's own thread is busy opening a video, seconds on a slow network).
  bool m_cacheStalled = false;
  double m_cacheSec = 0;
  int64_t m_dropVo = 0, m_dropDec = 0, m_delayed = 0, m_mistimed = 0;
  double m_framesDue = 0, m_lastPos = -1;   // frames that were due since the file loaded (for the drop ratio)
  QString m_netInfo;                        // "Network: 48 Mbps · 34 s buffered" in the stream details
  QString m_title, m_channel, m_status, m_streamInfo;
  QString m_streamBase, m_decoder;   // streamInfo = what plays + how it is decoded + the network
  void updateStreamInfo();
  bool m_live = false, m_loop = false, m_eof = false, m_audioOnly = false;
  QString m_thumbnail;
  bool m_busy = false, m_paused = false;
  double m_duration = 0, m_position = 0, m_volume = 100;
  bool m_muted = false;
  struct Report { std::shared_ptr<Playing> p; bool started = false; double from = 0, last = 0; qint64 sentMs = 0; } m_report;
  struct Quality { int height; QString label; bool once; };   // once: above 4K, for the video it was chosen on
  std::vector<Quality> m_qualities;
  int m_wantHdr = -1;                                    // the setting "player/hdr"; -1: not chosen
  int m_wantHeight = 0;                                  // 0: Auto (Abr); kept for later videos
  int m_onceHeight = 0;                                  // above 4K, chosen for this video: goes before m_wantHeight
  int chosenHeight() const { return m_onceHeight ? m_onceHeight : m_wantHeight; }
  double screenHeadroom() const;                         // the player's part: how much brighter than white the window's screen goes
  bool screenGlows() const;
  int screenRows() const;                                // the window's screen, in pixels
  void logOffer(const Playing& p) const;
  bool m_wantAudioOnly = false;                          // Audio only, chosen for this video (each video starts with video)
  std::vector<std::pair<QString, QString>> m_audio;     // language, name
  int m_audioIndex = -1;
  QString m_audioLang, m_playingQuality;
  QStringList m_subNames;
  int m_subIndex = -1, m_subTicket = 0;
  QString m_subLang;                                    // the language last chosen ("" none); kept when turned off
  bool m_subOn = false;                                 // subtitles wanted: later videos start with them
  int subtitleFor(const QString& lang) const;          // that language's track of the video playing (written first), -1
  QByteArray m_subText;                                 // WebVTT of the chosen track
  bool m_fileLoaded = false;
  double m_speed = 1, m_subLift = 0;
};

// YouTube links, for the search bar and the tabs (no player needed).
class Links : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
 public:
  Q_INVOKABLE bool isLink(const QString& text) const;            // a youtube.com or youtu.be link to a video
  Q_INVOKABLE QString videoId(const QString& linkOrId) const;   // "" if none
  // A card clicked for a new tab (NewTabOpener.qml) says so here, with the tab's name; the page being opened takes it.
  Q_INVOKABLE void askNewTab(const QString& title) { m_newTab = true; m_newTabTitle = title; }
  Q_INVOKABLE bool takeNewTab() { const bool asked = m_newTab; m_newTab = false; return asked; }
  Q_INVOKABLE QString newTabTitle() const { return m_newTabTitle; }
  Q_INVOKABLE bool ctrlHeld() const;
 private:
  bool m_newTab = false;
  QString m_newTabTitle;
};
