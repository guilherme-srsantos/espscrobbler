#pragma once

#include <string>

#include "acoustid.h"
#include "audio_capture.h"
#include "fingerprinter.h"
#include "lastfm.h"

enum class State {
  Idle,
  Arming,
  Capturing,
  Lookup,
  Playing,
};

class Scrobbler {
 public:
  void begin(AudioCapture &audio, Fingerprinter &fp, AcoustId &acoustid, LastFm &lastfm);
  void update();
  void audioTaskLoop();
  void buttonPress(bool longPress);
  State state() const { return state_; }
  const TrackInfo &currentTrack() const { return current_; }
  bool trackKnown() const { return known_; }
  bool fingerprintReady() const { return fpReady_; }
  bool fpStartFailed() const { return fpStartFailed_; }

 private:
  void startCapture();
  void abortCapture();
  void doLookup();
  void endTrack(bool scrobble);
  bool signalPresent() const;
  unsigned long playedSecs() const;

  AudioCapture *audio_;
  Fingerprinter *fp_;
  AcoustId *acoustid_;
  LastFm *lastfm_;

  State state_ = State::Idle;
  unsigned long armStartMs_ = 0;
  unsigned long lastSignalMs_ = 0;
  unsigned long trackStartMs_ = 0;
  unsigned long stateEnteredMs_ = 0;

  TrackInfo current_;
  bool known_ = false;

  volatile bool capturing_ = false;
  volatile bool finishRequested_ = false;
  volatile bool fpReady_ = false;
  volatile bool fpStartFailed_ = false;
  volatile float fpSeconds_ = 0;
  std::string fingerprint_;
  void *mutex_ = nullptr;
};
