#pragma once

#include <string>

#include "chromaprint.h"

class Fingerprinter {
 public:
  bool begin(int sampleRate, int channels);
  void start();
  void feed(const int16_t *samples, int numSamples);
  std::string finish();
  float secondsFed() const { return secondsFed_; }

 private:
  ChromaprintContext *ctx_ = nullptr;
  int sampleRate_ = 0;
  int channels_ = 0;
  float secondsFed_ = 0;
};
