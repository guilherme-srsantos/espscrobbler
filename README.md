# esp-scrobbler

Scrobbles vinyl records to Last.fm. An ESP32 listens to your turntable's line
output via a PCM1808 I2S ADC, fingerprints the audio on-device with
[Chromaprint](https://github.com/acoustid/chromaprint) (bit-identical to
official `fpcalc`), identifies tracks via [AcoustID](https://acoustid.org),
and scrobbles them to [Last.fm](https://last.fm).

## How it works

1. I2S ADC (PCM1808) digitizes the turntable's RCA output at 48 kHz
   (chromaprint resamples internally to ~11 kHz mono)
2. When signal is detected for >1.5 s, it captures ~45 s of audio through
   Chromaprint (ported to the ESP32, bit-identical to upstream `fpcalc`)
3. The compressed fingerprint (~1-3 KB) is sent to the free AcoustID lookup API
4. On a match: `track.updateNowPlaying`; when the track ends (silence >3.5 s or
   15 min cap): `track.scrobble`
5. Status shown on OLED (optional)

## BOM

| Part | Notes |
|---|---|
| ESP32 DevKitC (D0WD-V3, 4 MB flash) | the regular ESP32, not the S3 |
| PCM1808 I2S ADC breakout | must be strapped to **I2S format**, **slave** mode (see jumpers below) |
| Tactile button | optional, uses the BOOT button otherwise |
| SSD1306 128x64 I2C OLED | optional, enable with `-DENABLE_DISPLAY=1` |
| RCA cable + 2x 1 µF caps + 2x 100 kΩ | AC-couple/bias if your breakout has no input stage |

## Wiring

### ESP32 → PCM1808 (I2S)

```
ESP32                  PCM1808 breakout
─────                  ────────────────
GPIO 13 ─────────────── BCK
GPIO 14 ─────────────── LRCK
GPIO 27 ─────────────── DOUT
3V3     ─────────────── VDD
GND     ─────────────── GND
```

### RCA input → PCM1808

```
RCA Left  ──[1µF]──┬── PCM1808 VINL+
                   └──[100kΩ]── PCM1808 VCOM

RCA Right ──[1µF]──┬── PCM1808 VINR+
                   └──[100kΩ]── PCM1808 VCOM
```

### Button

```
ESP32 GPIO 25 ──┬── tactile switch ── GND
                │
            (internal pull-up)
```

### SSD1306 128x64 OLED (optional, I2C)

```
ESP32 GPIO 32 ─────────────── SDA
ESP32 GPIO 33 ─────────────── SCL
3V3           ─────────────── VCC
GND           ─────────────── GND
```

- I2C address `0x3C` (the common 0x3C/0x3D breakout default; check the
  back-of-board solder jumper if yours is 0x3D and change it in
  `src/display.cpp`)
- No reset pin needed — the driver runs without one (`-1`)
- On the ESP32-S3 build the same display uses **GPIO 8 (SDA) / GPIO 9 (SCL)**
  (see `src/pins.h`)
- Enabled by `-DENABLE_DISPLAY=1` (already set in `platformio.ini`)

### PCM1808 breakout jumpers (back of board)

| Jumper | Set to 
 |
|--------|--------|
| M-48K  | SHORT  |
| M-96K  | OPEN   |
| SLAVE  | SHORT  |
| I2S-24 | OPEN   |
| LJ-24  | SHORT  |

### Power

- ESP32 powers from **USB** (5V rail on breadboard)
- PCM1808 VDD → **3V3** (from ESP32)
- Common **GND** rail between all modules
- Do NOT connect PCM1808 SCKI — the onboard 24.576 MHz oscillator drives it

## Setup

### 1. API keys

- Last.fm: create an API account at https://www.last.fm/api/account/create
  (callback URL can be anything). You need `api_key` and `api_secret`.
- AcoustID: register an application at https://acoustid.org/new-application
  to get a `client` key. Free for non-commercial use.

### 2. Secrets

```bash
cp data/secrets.json.example data/secrets.json
# edit data/secrets.json with your WiFi + Last.fm + AcoustID credentials
```

`data/secrets.json` is git-ignored. It is flashed to LittleFS, not baked into
the firmware.

### 3. Flash

```bash
pio run -e esp32 -t upload        # firmware
pio run -e esp32 -t uploadfs      # secrets (LittleFS)
pio device monitor                # watch it work
```

If you later get an ESP32-S3, use `-e esp32-s3` instead.

## Controls

- **Short press button** while playing: end track + scrobble now
- **Long press (>1 s)**: discard current track without scrobbling

## Tuning

All thresholds live in `src/pins.h`:

- `SIGNAL_RMS_THRESHOLD` (0.004) - raise if surface noise triggers false starts
- `SILENCE_HOLD_MS` (3500) - silence needed to consider a track over
- `FINGERPRINT_SECS` (45) - audio captured before each lookup
- `MIN_SCROBBLE_SECS` (60) - minimum play time before a scrobble is sent
- `MAX_TRACK_SECS` (900) - force re-identify on gapless sides

## Known limitations

- AcoustID coverage comes from MusicBrainz/digital submissions; obscure
  pressings may not match (amber LED, track skipped)
- Track changes on vinyl are detected via inter-track silence; gapless sides
  rely on the 15-minute cap
- Last.fm session is obtained via `auth.getMobileSession` (your password is
  stored only in LittleFS on the device)
- No BLE companion app: the classic ESP32 has no spare DRAM for NimBLE
  (~40 KB) once chromaprint (~148 KB), WiFi and I2S DMA are resident.
  Config is flashed to LittleFS instead (`pio run -t uploadfs`). Revisit on
  the ESP32-S3, which has PSRAM.
- The KiCad schematic's WS2812 status LED (GPIO 4) has no firmware support
  yet; the schematic also uses the ESP32-S3 pin variant (I2S 15/17/18,
  button GPIO 0) — see `src/pins.h`

## License

Firmware: MIT. The vendored `lib/chromaprint` is (C) Lukas Lalinsky,
LGPL-2.1, from acoustid/chromaprint v1.6.1 with one local patch:
`fingerprint_calculator.cpp` sizes its rolling integral image from the real
max classifier filter width (17 rows) instead of a hardcoded 257 — the
upstream lazy allocation (~24 KB contiguous on first feed) does not fit a
classic ESP32 next to everything else.
