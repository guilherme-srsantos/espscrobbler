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

static bool wifiConnect() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
  LOG("[wifi] connecting to %s\n", cfg.wifiSsid.c_str());
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) {
    LOG("[wifi] connect failed\n");
    return false;
  }
  LOG("[wifi] connected, ip %s\n", WiFi.localIP().toString().c_str());
  LOG("[wifi]   RSSI: %d dBm, MAC: %s\n", WiFi.RSSI(), WiFi.macAddress().c_str());
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  LOG("\n=== esp-scrobbler ===\n");
  LOG("[main] heap @ boot: %u max-alloc: %u\n", (unsigned)ESP.getFreeHeap(),
      (unsigned)ESP.getMaxAllocHeap());

#ifdef ENABLE_DISPLAY
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  displayInit();
#endif

  if (!configLoad(cfg)) {
    LOG("[main] no valid config, halting\n");
    for (;;) delay(1000);
  }

  // Init order is a heap-budget decision, learned the hard way:
  //   audio (29 KB) -> WiFi+login (~50 KB steady) -> chromaprint (148 KB)
  // WiFi driver init needs a large contiguous block, so it must run while the
  // heap is fresh. chromaprint_new has no internal null checks and its many
  // allocations (largest ~40 KB) fit the post-WiFi heap (~110 KB contiguous
  // available) — but only if it is created ONCE, here, and kept resident;
  // re-creating it after WiFi on/off cycles hits fragmentation and crashes.
  if (!audio.begin()) {
    LOG("[main] audio init failed, halting\n");
    for (;;) delay(1000);
  }
  LOG("[main] heap @ post-audio: %u max-alloc: %u\n",
      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  if (!wifiConnect()) {
    LOG("[wifi] initial connect failed, will retry\n");
  }

  configTime(0, 0, "pool.ntp.org", "time.nist.gov");

  acoustid.begin(cfg.acoustidClient.c_str());
  lastfm.begin(cfg.lastfmApiKey.c_str(), cfg.lastfmApiSecret.c_str(),
               cfg.lastfmUsername.c_str(), cfg.lastfmPassword.c_str());
  if (!lastfm.login()) {
    LOG("[main] last.fm login failed: %s\n", lastfm.lastError().c_str());
  }
  LOG("[main] heap @ post-login: %u max-alloc: %u\n",
      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  if (!fp.begin(AUDIO_SAMPLE_RATE, AUDIO_CHANNELS)) {
    LOG("[main] chromaprint init failed, halting\n");
    for (;;) delay(1000);
  }
  LOG("[main] heap @ post-chromaprint: %u max-alloc: %u\n",
      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  {
    int16_t buf[I2S_READ_FRAMES * AUDIO_CHANNELS];
    int n = audio.readFrames(buf, I2S_READ_FRAMES, 200);
    if (n > 0) {
      int16_t lo = 32767, hi = -32768;
      int zeroCount = 0;
      for (int i = 0; i < n * AUDIO_CHANNELS; i++) {
        if (buf[i] < lo) lo = buf[i];
        if (buf[i] > hi) hi = buf[i];
        if (buf[i] == 0) zeroCount++;
      }
      LOG("[adc] %d frames, range [%d .. %d], zeros=%d/%d\n", n, lo, hi,
          zeroCount, n * AUDIO_CHANNELS);
      if (lo == 0 && hi == 0)
        LOG("[adc] all zeros — check jumpers (M-48K/M-96K, SLAVE, I2S-24, LJ-24)\n");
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
  // Reconnect watchdog with cooldown so a dead AP can't wedge the loop.
  if (WiFi.status() != WL_CONNECTED) {
    static unsigned long lastRetry = 0;
    if (millis() - lastRetry > 15000) {
      lastRetry = millis();
      LOG("[wifi] lost connection, reconnecting\n");
      wifiConnect();
    }
  }

  if (buttonEvent) {
    buttonEvent = false;
    if (scrobbler.state() == State::Idle) {
      // Diagnostic: toggle WiFi to test whether the radio browns out the
      // PCM1808's analog front-end (input reads digital dither when WiFi on).
      if (WiFi.getMode() != WIFI_OFF) {
        LOG("[diag] wifi OFF — play audio and watch peak\n");
        WiFi.mode(WIFI_OFF);
        delay(200);
      } else {
        LOG("[diag] wifi ON\n");
        wifiConnect();
      }
    } else {
      scrobbler.buttonPress(buttonLong);
    }
  }

  scrobbler.update();

  static unsigned long lastRmsLog = 0;
  if (millis() - lastRmsLog > 500) {
    lastRmsLog = millis();
    LOG("[audio] rms=%.8f peak=%d heap=%u\n", audio.lastRms(), audio.lastPeak(),
        (unsigned)ESP.getFreeHeap());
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
