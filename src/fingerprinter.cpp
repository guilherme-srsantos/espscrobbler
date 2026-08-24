#include "fingerprinter.h"
#include "log.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

#include <math.h>

bool Fingerprinter::begin(int sampleRate, int channels) {
  sampleRate_ = sampleRate;
  channels_ = channels;
  return true;
}

// Heuristic gate: chromaprint_new needs ~186 KB total with ~32 KB
// contiguous blocks (kissfft). Creating on a heap that can't satisfy it
// yields a half-built context whose C allocations returned NULL silently —
// it detonates later in kiss_fftr. Callers should reboot (fresh heap) when
// the gate fails.
bool Fingerprinter::ensureReady() {
  if (ctx_) return true;
#ifdef ARDUINO
  if (ESP.getFreeHeap() < 200000 || ESP.getMaxAllocHeap() < 40000) {
    LOG("[fp] heap gate failed (free %u, max-alloc %u) — need fresh heap\n",
        (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    return false;
  }
#endif
  ctx_ = chromaprint_new(CHROMAPRINT_ALGORITHM_DEFAULT);
  if (!ctx_) {
    LOG("[fp] chromaprint_new failed\n");
    return false;
  }

  // Self-test the fresh context: push ~2.7 s of synthetic audio through the
  // full FFT/classifier pipeline and extract a fingerprint. The first
  // subfingerprint needs 16 chroma frames (~2.4 s), so a shorter burst
  // would come back empty even when everything works. A context with a
  // failed internal allocation crashes in kiss_fftr — better here, on a
  // gated heap, than mid-capture.
  chromaprint_start(ctx_, sampleRate_, channels_);
  static int16_t tone[4096];
  for (int i = 0; i < 4096; i++) tone[i] = (int16_t)(8000 * sinf(i * 0.05f));
  for (int i = 0; i < 64; i++) chromaprint_feed(ctx_, tone, 4096);
  chromaprint_finish(ctx_);
  char *fp = nullptr;
  bool ok = chromaprint_get_fingerprint(ctx_, &fp) && fp && fp[0];
  if (ok) chromaprint_dealloc(fp);
  LOG("[fp] self-test: %s\n", ok ? "ok" : "FAILED");
  if (!ok) {
    end();
    return false;
  }
  return true;
}

bool Fingerprinter::start() {
  if (!ensureReady()) return false;
  chromaprint_start(ctx_, sampleRate_, channels_);
  secondsFed_ = 0;
  return true;
}

void Fingerprinter::feed(const int16_t *samples, int numSamples) {
  secondsFed_ += (float)numSamples / (float)channels_ / (float)sampleRate_;
  if (!ctx_) return;
  chromaprint_feed(ctx_, samples, numSamples);
}

std::string Fingerprinter::finish() {
  std::string result;
  if (ctx_) {
    chromaprint_finish(ctx_);
    char *fp = nullptr;
    if (chromaprint_get_fingerprint(ctx_, &fp) && fp) {
      result = fp;
      chromaprint_dealloc(fp);
    }
  }
  end();  // free ~220 KB before the lookup needs it for WiFi + TLS
  return result;
}

void Fingerprinter::end() {
  if (!ctx_) return;
  chromaprint_free(ctx_);
  ctx_ = nullptr;
}
