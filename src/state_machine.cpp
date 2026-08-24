#include "state_machine.h"
#include "log.h"
#include "pins.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static unsigned long epochNow() {
  time_t t = time(nullptr);
  return (t > 1700000000) ? (unsigned long)t : 0;
}

void Scrobbler::begin(AudioCapture &audio, Fingerprinter &fp, AcoustId &acoustid,
                      LastFm &lastfm) {
  audio_ = &audio;
  fp_ = &fp;
  acoustid_ = &acoustid;
  lastfm_ = &lastfm;
  mutex_ = xSemaphoreCreateMutex();
}

bool Scrobbler::signalPresent() const { return audio_->lastRms() > SIGNAL_RMS_THRESHOLD; }

unsigned long Scrobbler::playedSecs() const {
  return (millis() - trackStartMs_) / 1000UL;
}

void Scrobbler::startCapture() {
  if (!fp_->start()) {
    // chromaprint context couldn't be built (heap) — main() reboots for a
    // fresh-heap retry; the ~5 s cost is acceptable mid-track.
    fpStartFailed_ = true;
    return;
  }
  capturing_ = true;
  finishRequested_ = false;
  fpReady_ = false;
  fpSeconds_ = 0;
  state_ = State::Capturing;
  stateEnteredMs_ = millis();
  LOG("[sm] audio detected, capturing fingerprint\n");
}

void Scrobbler::abortCapture() {
  capturing_ = false;
  finishRequested_ = false;
  fpReady_ = false;
  state_ = State::Idle;
  stateEnteredMs_ = millis();
  LOG("[sm] capture aborted (signal lost)\n");
}

void Scrobbler::doLookup() {
  state_ = State::Lookup;
  stateEnteredMs_ = millis();

  std::string fp;
  xSemaphoreTake((SemaphoreHandle_t)mutex_, portMAX_DELAY);
  fp = fingerprint_;
  xSemaphoreGive((SemaphoreHandle_t)mutex_);

  int duration = (int)fpSeconds_;
  LOG("[sm] lookup: %d s of audio, fingerprint %u bytes\n", duration, (unsigned)fp.length());

  TrackInfo match;
  std::string error;
  bool ok = acoustid_->lookup(fp, duration, match, error);

  trackStartMs_ = millis() - (unsigned long)duration * 1000UL;
  if (ok) {
    current_ = match;
    known_ = true;
    LOG("[sm] matched: %s - %s [%s]\n", match.artist.c_str(), match.title.c_str(),
        match.album.c_str());
    if (lastfm_->loggedIn()) {
      if (lastfm_->nowPlaying(match.artist, match.title, match.album)) {
        LOG("[lastfm] now playing updated\n");
      } else {
        LOG("[lastfm] now playing failed: %s\n", lastfm_->lastError().c_str());
      }
    }
  } else {
    known_ = false;
    current_ = TrackInfo();
    LOG("[sm] no match: %s\n", error.c_str());
  }
  state_ = State::Playing;
  stateEnteredMs_ = millis();
  lastSignalMs_ = millis();
}

void Scrobbler::endTrack(bool scrobble) {
  unsigned long played = playedSecs();
  LOG("[sm] track ended (%lus), known=%d, scrobble=%d\n", played, known_, scrobble);

  if (scrobble && known_ && played >= MIN_SCROBBLE_SECS && lastfm_->loggedIn()) {
    unsigned long now = epochNow();
    if (now == 0) {
      LOG("[lastfm] clock not synced, skipping scrobble\n");
    } else if (lastfm_->scrobble(current_.artist, current_.title, current_.album,
                                   now - played)) {
      LOG("[lastfm] scrobbled: %s - %s\n", current_.artist.c_str(), current_.title.c_str());
    } else {
      LOG("[lastfm] scrobble failed: %s\n", lastfm_->lastError().c_str());
    }
  }

  known_ = false;
  current_ = TrackInfo();
  state_ = State::Idle;
  stateEnteredMs_ = millis();
}

void Scrobbler::audioTaskLoop() {
  static int16_t stereo[I2S_READ_FRAMES * AUDIO_CHANNELS];

  int n = audio_->readFrames(stereo, I2S_READ_FRAMES, 100);
  if (n <= 0) {
    vTaskDelay(1);
    return;
  }

  if (signalPresent()) lastSignalMs_ = millis();

  if (capturing_) {
    fp_->feed(stereo, n * AUDIO_CHANNELS);
    fpSeconds_ = fp_->secondsFed();
    if (finishRequested_) {
      std::string fp = fp_->finish();
      xSemaphoreTake((SemaphoreHandle_t)mutex_, portMAX_DELAY);
      fingerprint_ = fp;
      xSemaphoreGive((SemaphoreHandle_t)mutex_);
      capturing_ = false;
      finishRequested_ = false;
      fpReady_ = true;
    }
  }
}

void Scrobbler::update() {
  unsigned long now = millis();

  switch (state_) {
    case State::Idle:
      if (signalPresent()) {
        armStartMs_ = now;
        lastSignalMs_ = now;
        state_ = State::Arming;
        stateEnteredMs_ = now;
      }
      break;

    case State::Arming:
      if (!signalPresent() && now - lastSignalMs_ > 500) {
        state_ = State::Idle;
        stateEnteredMs_ = now;
      } else if (now - armStartMs_ >= SIGNAL_HOLD_MS) {
        startCapture();
      }
      break;

    case State::Capturing:
      if (fpSeconds_ >= FINGERPRINT_SECS) {
        finishRequested_ = true;
      }
      if (fpReady_) {
        doLookup();
      } else if (now - lastSignalMs_ > SILENCE_HOLD_MS) {
        abortCapture();
      }
      break;

    case State::Lookup:
      break;

    case State::Playing: {
      unsigned long played = playedSecs();
      bool silent = now - lastSignalMs_ > SILENCE_HOLD_MS;
      if (silent || played >= MAX_TRACK_SECS) {
        endTrack(true);
      }
      break;
    }
  }
}

void Scrobbler::buttonPress(bool longPress) {
  LOG("[sm] button %s press in state %d\n", longPress ? "long" : "short", (int)state_);
  switch (state_) {
    case State::Playing:
      endTrack(!longPress);
      break;
    case State::Capturing:
    case State::Arming:
      if (longPress) abortCapture();
      break;
    default:
      break;
  }
}
