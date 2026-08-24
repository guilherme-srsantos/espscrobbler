#include "audio_capture.h"
#include "log.h"
#include "pins.h"

#include "driver/i2s.h"

bool AudioCapture::begin() {
  i2s_config_t i2sConfig = {
      .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
      .sample_rate = AUDIO_SAMPLE_RATE,
      .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
      .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
      .communication_format = I2S_COMM_FORMAT_STAND_I2S,
      .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
      // 4 x 4 KB = 16 KB of DMA buffers (~42 ms @ 48 kHz stereo). This was 8
      // buffers (32 KB); trimmed because chromaprint + WiFi + DMA cannot all
      // be heap-resident at once on the classic ESP32.
      // No MCLK output: PCM1808 boards with an onboard oscillator (SCKI
      // self-driven) must NOT have the ESP32 driving MCLK into them. Only
      // the S3 board routes mck via PIN_I2S_MCLK.
      .dma_buf_count = 4,
      .dma_buf_len = 1024,
      .use_apll = false,
      .tx_desc_auto_clear = false,
      .fixed_mclk = 0,
#ifdef BOARD_HAS_PSRAM
      .mclk_multiple = I2S_MCLK_MULTIPLE_256,
      .bits_per_chan = I2S_BITS_PER_CHAN_32BIT,
#endif
  };

  if (i2s_driver_install(I2S_NUM_0, &i2sConfig, 0, nullptr) != ESP_OK) {
    LOG("[audio] i2s_driver_install failed\n");
    return false;
  }

  i2s_pin_config_t pins = {
#ifdef BOARD_HAS_PSRAM
      .mck_io_num = PIN_I2S_MCLK,
#endif
      .bck_io_num = PIN_I2S_BCLK,
      .ws_io_num = PIN_I2S_WS,
      .data_out_num = I2S_PIN_NO_CHANGE,
      .data_in_num = PIN_I2S_DIN,
  };
  if (i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) {
    LOG("[audio] i2s_set_pin failed\n");
    return false;
  }

  rawBufBytes_ = I2S_READ_FRAMES * AUDIO_CHANNELS * sizeof(int32_t);
  rawBuf_ = (int32_t *)malloc(rawBufBytes_);
  if (!rawBuf_) {
    LOG("[audio] raw buffer alloc failed\n");
    return false;
  }

  LOG("[audio] I2S ready: %d Hz, pins bclk/ws/din = %d/%d/%d\n",
                AUDIO_SAMPLE_RATE, PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DIN);
  return true;
}

int AudioCapture::readFrames(int16_t *stereo, int maxFrames, uint32_t timeoutMs) {
  if (!rawBuf_) return 0;

  int cap = (int)(rawBufBytes_ / (AUDIO_CHANNELS * sizeof(int32_t)));
  int frames = maxFrames < cap ? maxFrames : cap;

  size_t bytesRead = 0;
  esp_err_t err = i2s_read(I2S_NUM_0, rawBuf_, frames * AUDIO_CHANNELS * sizeof(int32_t),
                           &bytesRead, pdMS_TO_TICKS(timeoutMs));
  if (err != ESP_OK || bytesRead == 0) {
    rms_ = 0;
    return 0;
  }

  int got = bytesRead / (AUDIO_CHANNELS * sizeof(int32_t));

  uint64_t sumSq = 0, sumSqL = 0, sumSqR = 0;
  int maxAbs = peak_, maxL = peakL_, maxR = peakR_;
  for (int i = 0; i < got; i++) {
    int32_t l = rawBuf_[i * 2];
    int32_t r = rawBuf_[i * 2 + 1];
    int16_t ls = (int16_t)(l >> 16);
    int16_t rs = (int16_t)(r >> 16);
    stereo[i * 2] = ls;
    stereo[i * 2 + 1] = rs;
    int al = ls < 0 ? -ls : ls;
    int ar = rs < 0 ? -rs : rs;
    if (al > maxAbs) maxAbs = al;
    if (ar > maxAbs) maxAbs = ar;
    if (al > maxL) maxL = al;
    if (ar > maxR) maxR = ar;
    sumSqL += (uint64_t)((int64_t)ls * ls);
    sumSqR += (uint64_t)((int64_t)rs * rs);
    int32_t m = ls + rs;
    sumSq += (uint64_t)((int64_t)m * m);
  }
  peak_ = maxAbs;
  peakL_ = maxL;
  peakR_ = maxR;
  double mean = (double)sumSq / (double)(got * 4);
  rms_ = (float)sqrt(mean) / 32768.0f;
  rmsL_ = (float)sqrt((double)sumSqL / got) / 32768.0f;
  rmsR_ = (float)sqrt((double)sumSqR / got) / 32768.0f;

  return got;
}

void AudioCapture::dumpRaw() {
  if (!rawBuf_) return;
  size_t bytesRead = 0;
  i2s_read(I2S_NUM_0, rawBuf_, 8 * AUDIO_CHANNELS * sizeof(int32_t), &bytesRead, pdMS_TO_TICKS(200));
  int got = bytesRead / (AUDIO_CHANNELS * sizeof(int32_t));
  LOG("[adc-raw] %d frames, %d bytes\n", got, (int)bytesRead);
  for (int i = 0; i < got && i < 4; i++) {
    LOG("[adc-raw]   L=0x%08x R=0x%08x\n", (uint32_t)rawBuf_[i*2], (uint32_t)rawBuf_[i*2+1]);
  }
}