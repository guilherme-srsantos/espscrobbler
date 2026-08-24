#pragma once

#include <Arduino.h>

class AudioCapture {
 public:
  bool begin();
  int readFrames(int16_t *stereo, int maxFrames, uint32_t timeoutMs);
  float lastRms() const { return rms_; }
  int lastPeak() const { return peak_; }
  int lastPeakL() const { return peakL_; }
  int lastPeakR() const { return peakR_; }
  float lastRmsL() const { return rmsL_; }
  float lastRmsR() const { return rmsR_; }
  void resetPeak() { peak_ = peakL_ = peakR_ = 0; }
  void dumpRaw();  // diagnostic: print raw 32-bit I2S samples

 private:
  void *rxHandle_ = nullptr;
  int32_t *rawBuf_ = nullptr;
  size_t rawBufBytes_ = 0;
  volatile float rms_ = 0.0f;
  volatile int peak_ = 0;   // max |L| or |R| since last resetPeak()
  volatile int peakL_ = 0;  // per-channel: identifies which contact carries
  volatile int peakR_ = 0;  // signal and whether L/R are anti-phase
  volatile float rmsL_ = 0.0f;
  volatile float rmsR_ = 0.0f;
};
