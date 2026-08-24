#pragma once

#include <string>

#include "chromaprint.h"

// Phase-based memory residency: the chromaprint context (~220 KB fed) and
// the WiFi driver (~72 KB) cannot coexist in the classic ESP32's ~286 KB
// heap. The context is created lazily (fresh or gated), used for one
// capture, and freed by finish() before the lookup brings WiFi up.
class Fingerprinter {
 public:
  bool begin(int sampleRate, int channels);  // records params only
  bool ensureReady();  // create context (+ self-test) if not resident
  bool start();        // (re)start a capture; creates+tests if needed
  void feed(const int16_t *samples, int numSamples);
  std::string finish();  // extract fingerprint and free the context
  void end();            // free the context without extracting
  bool ready() const { return ctx_ != nullptr; }
  float secondsFed() const { return secondsFed_; }

 private:
  ChromaprintContext *ctx_ = nullptr;
  int sampleRate_ = 0;
  int channels_ = 0;
  float secondsFed_ = 0;
};
