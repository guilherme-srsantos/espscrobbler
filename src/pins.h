#pragma once

#include <Arduino.h>

// GPIO — overridable from platformio.ini build_flags

#ifndef PIN_I2S_MCLK
#define PIN_I2S_MCLK 16  // S3 only; ignored on ESP32 (PCM1808 has onboard oscillator)
#endif
#ifndef PIN_I2S_BCLK
#if defined(BOARD_HAS_PSRAM)
#define PIN_I2S_BCLK 15
#else
#define PIN_I2S_BCLK 13
#endif
#endif
#ifndef PIN_I2S_WS
#if defined(BOARD_HAS_PSRAM)
#define PIN_I2S_WS 17
#else
#define PIN_I2S_WS 14
#endif
#endif
#ifndef PIN_I2S_DIN
#if defined(BOARD_HAS_PSRAM)
#define PIN_I2S_DIN 18
#else
#define PIN_I2S_DIN 27
#endif
#endif

#ifndef PIN_BUTTON
#if defined(BOARD_HAS_PSRAM)
#define PIN_BUTTON 0   // BOOT button on S3
#else
#define PIN_BUTTON 25  // tactile switch to GND (BOOT button on GPIO 0 still works for flashing)
#endif
#endif

#ifndef PIN_OLED_SDA
#if defined(BOARD_HAS_PSRAM)
#define PIN_OLED_SDA 8
#else
#define PIN_OLED_SDA 32
#endif
#endif
#ifndef PIN_OLED_SCL
#if defined(BOARD_HAS_PSRAM)
#define PIN_OLED_SCL 9
#else
#define PIN_OLED_SCL 33
#endif
#endif

// Must match the PCM1808 breakout straps (M-48K SHORT + SLAVE SHORT with
// the onboard 24.576 MHz SCKI = 512fs). A mismatch (e.g. 96k with M-48K
// strapped) makes the chip output digital zero — constant ~1-LSB data and
// rms pinned at exactly 0.00001526 regardless of input.
#define AUDIO_SAMPLE_RATE 48000
#define AUDIO_CHANNELS 2

#define I2S_READ_FRAMES 1024

#define SIGNAL_RMS_THRESHOLD 0.001f
#define SIGNAL_HOLD_MS 1500
#define SILENCE_HOLD_MS 3500
#define FINGERPRINT_SECS 45
#define MIN_SCROBBLE_SECS 60
#define MAX_TRACK_SECS (15 * 60)
#define LOOKUP_RETRY_SECS 30