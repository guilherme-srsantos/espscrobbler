#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>

#include "acoustid.h"
#include "audio_capture.h"
#include "config.h"
#include "display.h"
#include "fingerprinter.h"
#include "lastfm.h"
#include "log.h"
#include "pins.h"
#include "state_machine.h"

// Classic ESP32 heap budget (~286 KB free at boot) cannot hold the
// chromaprint context (~220 KB while fed) and the WiFi driver (~72 KB
// steady, ~40 KB more for TLS) at the same time. Memory is therefore
// phase-owned:
//
//   Boot/Idle/Arming/Capturing -> chromaprint resident, WiFi OFF
//   Lookup/Playing            -> chromaprint freed by finish(), WiFi ON
//
// WiFi comes up only after a fingerprint is extracted, and goes down when
// the next track arms. If a per-track chromaprint re-create hits a
// fragmented heap (heap gate in Fingerprinter::ensureReady), the device
// reboots — boot always creates the context on a fresh heap, and a ~5 s
// restart mid-track costs nothing on vinyl.

static Config cfg;
static AudioCapture audio;
static Fingerprinter fp;
static AcoustId acoustid;
static LastFm lastfm;
static Scrobbler scrobbler;

static TaskHandle_t audioTaskHandle = nullptr;
static unsigned long buttonDownMs = 0;
static volatile bool buttonEvent = false;
static volatile bool buttonLong = false;

static void audioTask(void *) {
  for (;;) {
    scrobbler.audioTaskLoop();
  }
}

static void IRAM_ATTR buttonIsr() {
  static unsigned long lastEdge = 0;
  unsigned long now = millis();
  if (now - lastEdge < 50) return;
  lastEdge = now;

  if (digitalRead(PIN_BUTTON) == LOW) {
    buttonDownMs = now;
  } else if (buttonDownMs != 0) {
    buttonLong = (now - buttonDownMs) > 1000;
    buttonEvent = true;
    buttonDownMs = 0;
  }
}

static bool wifiResume() {
  if (WiFi.status() == WL_CONNECTED) return true;
  LOG("[wifi] resuming (heap %u)\n", (unsigned)ESP.getFreeHeap());
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) {
    LOG("[wifi] resume failed\n");
    return false;
  }
  LOG("[wifi] connected, ip %s (heap %u)\n", WiFi.localIP().toString().c_str(),
      (unsigned)ESP.getFreeHeap());
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  if (!lastfm.loggedIn()) {
    if (lastfm.login()) {
      LOG("[lastfm] logged in\n");
    } else {
      LOG("[lastfm] login failed: %s\n", lastfm.lastError().c_str());
    }
  }
  return true;
}

static void wifiSuspend() {
  if (WiFi.getMode() == WIFI_OFF) return;
  LOG("[wifi] suspending for capture\n");
  WiFi.mode(WIFI_OFF);
  delay(200);  // let the driver deinit and release its heap
}

void setup() {
  Serial.begin(115200);
  delay(500);
  LOG("\n=== esp-scrobbler ===\n");
  LOG("[main] heap @ boot: %u max-alloc: %u\n", (unsigned)ESP.getFreeHeap(),
      (unsigned)ESP.getMaxAllocHeap());

#ifdef ENABLE_DISPLAY
  displayInit();  // hang-proof probe, both pin orientations
#endif

  if (!configLoad(cfg)) {
    LOG("[main] no valid config, halting\n");
    for (;;) delay(1000);
  }

  if (!audio.begin()) {
    LOG("[main] audio init failed, halting\n");
    for (;;) delay(1000);
  }
  LOG("[main] heap @ post-audio: %u max-alloc: %u\n",
      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  // WiFi NEVER comes up before this point: the chromaprint context is
  // created on the fresh boot heap (the only place it's guaranteed to fit
  // whole) and stays resident through the first capture.
  fp.begin(AUDIO_SAMPLE_RATE, AUDIO_CHANNELS);
  if (!fp.ensureReady()) {
    LOG("[main] chromaprint init failed on a fresh heap, halting\n");
    for (;;) delay(1000);
  }
  LOG("[main] heap @ post-chromaprint: %u max-alloc: %u\n",
      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  acoustid.begin(cfg.acoustidClient.c_str());
  lastfm.begin(cfg.lastfmApiKey.c_str(), cfg.lastfmApiSecret.c_str(),
               cfg.lastfmUsername.c_str(), cfg.lastfmPassword.c_str());

  {
    int16_t buf[I2S_READ_FRAMES * AUDIO_CHANNELS];
    int n = audio.readFrames(buf, I2S_READ_FRAMES, 200);
    if (n > 0) {
      int16_t lo = 32767, hi = -32768;
      for (int i = 0; i < n * AUDIO_CHANNELS; i++) {
        if (buf[i] < lo) lo = buf[i];
        if (buf[i] > hi) hi = buf[i];
      }
      LOG("[adc] %d frames, range [%d .. %d]\n", n, lo, hi);
    } else {
      LOG("[adc] no data — check wiring\n");
    }
    audio.dumpRaw();
  }

  scrobbler.begin(audio, fp, acoustid, lastfm);

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), buttonIsr, CHANGE);

  xTaskCreatePinnedToCore(audioTask, "audio", 16384, nullptr, 1, &audioTaskHandle, 0);

  LOG("[main] ready, drop the needle\n");
}

void loop() {
  State prev = scrobbler.state();

  // Fingerprint extracted (audio task already freed the context): bring
  // WiFi up BEFORE update() so doLookup runs connected.
  if (scrobbler.state() == State::Capturing && scrobbler.fingerprintReady()) {
    wifiResume();
  }

  scrobbler.update();
  State now = scrobbler.state();

  if (now != prev) {
    if (now == State::Arming) {
      // Capture is imminent: chromaprint is about to feed — free WiFi's
      // heap first (the reverse transition happens via finish()).
      wifiSuspend();
      LOG("[main] heap @ capture start: %u max-alloc: %u\n",
          (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    }
  }

  // chromaprint couldn't be rebuilt after WiFi (fragmented heap) — reboot
  // re-creates it on the fresh boot heap; the record is still playing.
  if (scrobbler.fpStartFailed()) {
    LOG("[main] capture start failed, rebooting for fresh heap\n");
    delay(500);
    ESP.restart();
  }

  if (buttonEvent) {
    buttonEvent = false;
    if (scrobbler.state() == State::Idle) {
      // Diagnostic: toggle WiFi to test radio effects on the audio chain.
      if (WiFi.getMode() != WIFI_OFF) {
        LOG("[diag] wifi OFF\n");
        wifiSuspend();
      } else {
        LOG("[diag] wifi ON\n");
        wifiResume();
      }
    } else {
      scrobbler.buttonPress(buttonLong);
    }
  }

  // Reconnect watchdog — only in phases that own the network.
  if ((now == State::Lookup || now == State::Playing) &&
      WiFi.getMode() != WIFI_OFF && WiFi.status() != WL_CONNECTED) {
    static unsigned long lastRetry = 0;
    if (millis() - lastRetry > 15000) {
      lastRetry = millis();
      LOG("[wifi] lost connection, reconnecting\n");
      wifiResume();
    }
  }

  static unsigned long lastRmsLog = 0;
  if (millis() - lastRmsLog > 500) {
    lastRmsLog = millis();
    LOG("[audio] L rms=%.5f pk=%-5d | R rms=%.5f pk=%-5d | mix rms=%.5f heap=%u\n",
        audio.lastRmsL(), audio.lastPeakL(), audio.lastRmsR(), audio.lastPeakR(),
        audio.lastRms(), (unsigned)ESP.getFreeHeap());
    audio.resetPeak();
  }

#ifdef ENABLE_DISPLAY
  static unsigned long lastDisplay = 0;
  if (millis() - lastDisplay > 250) {
    lastDisplay = millis();
    const char *stateNames[] = {"idle", "arming", "fingerprinting", "looking up", "playing"};
    char line2[22], line3[22];
    if (scrobbler.trackKnown()) {
      snprintf(line2, sizeof(line2), "%.21s", scrobbler.currentTrack().artist.c_str());
      snprintf(line3, sizeof(line3), "%.21s", scrobbler.currentTrack().title.c_str());
    } else {
      line2[0] = line3[0] = 0;
    }
    displayUpdate(stateNames[(int)scrobbler.state()], line2, line3, audio.lastRms());
  }
#endif

  delay(20);
}
