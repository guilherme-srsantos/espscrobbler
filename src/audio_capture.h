#pragma once

#include <Arduino.h>

class AudioCapture {
 public:
  bool begin();
  int readFrames(int16_t *stereo, int maxFrames, uint32_t timeoutMs);
  float lastRms() const { return rms_; }
  int lastPeak() const { return peak_; }
  void resetPeak() { peak_ = 0; }
  void dumpRaw();  // diagnostic: print raw 32-bit I2S samples

 private:
  void *rxHandle_ = nullptr;
  int32_t *rawBuf_ = nullptr;
  size_t rawBufBytes_ = 0;
  volatile float rms_ = 0.0f;
  volatile int peak_ = 0;  // max |sample| since last resetPeak()
};
