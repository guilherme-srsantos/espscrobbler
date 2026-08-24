#include "fingerprinter.h"
#include "log.h"

bool Fingerprinter::begin(int sampleRate, int channels) {
  sampleRate_ = sampleRate;
  channels_ = channels;
  // Created here, at boot, BEFORE WiFi/TLS churn fragments the heap.
  // chromaprint_new has no internal null checks: if an allocation fails it
  // returns a half-built context that crashes later, so this must run while
  // the heap is fresh. It stays resident for the device's lifetime — the
  // classic ESP32 budget allows chromaprint + I2S + WiFi concurrently
  // (~66 KB margin) but NOT re-creating it after WiFi has run.
  ctx_ = chromaprint_new(CHROMAPRINT_ALGORITHM_DEFAULT);
  if (!ctx_) {
    LOG("[fp] chromaprint_new failed\n");
    return false;
  }
  LOG("[fp] chromaprint %s ready\n", chromaprint_get_version());
  return true;
}

void Fingerprinter::start() {
  if (!ctx_) return;
  chromaprint_start(ctx_, sampleRate_, channels_);
  secondsFed_ = 0;
}

void Fingerprinter::feed(const int16_t *samples, int numSamples) {
  secondsFed_ += (float)numSamples / (float)channels_ / (float)sampleRate_;
  if (!ctx_) return;
  chromaprint_feed(ctx_, samples, numSamples);
}

std::string Fingerprinter::finish() {
  std::string result;
  if (!ctx_) return result;
  chromaprint_finish(ctx_);
  char *fp = nullptr;
  if (chromaprint_get_fingerprint(ctx_, &fp) && fp) {
    result = fp;
    chromaprint_dealloc(fp);
  }
  return result;
}
