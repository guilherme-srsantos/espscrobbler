#include "display.h"

#ifdef ENABLE_DISPLAY

#include <Adafruit_SSD1306.h>
#include "log.h"
#include "pins.h"

static Adafruit_SSD1306 oled(128, 64, &Wire, -1);
static bool ok = false;
static uint32_t frame = 0;

// Hang-proof bit-banged I2C address probe with bus recovery. The hardware
// Wire driver blocks forever if a miswired/unpowered slave holds a line low
// (e.g. crossed SDA/SCL: the display ACKs onto the master's clock). This
// probe bounds every wait, recovers a stuck bus, and returns an ACK verdict.
static bool i2cProbe(uint8_t sda, uint8_t scl, uint8_t addr) {
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delayMicroseconds(5);

  // bus recovery: if SDA is held low, clock SCL (up to 9 pulses) to let the
  // slave release it
  for (int i = 0; i < 9 && digitalRead(sda) == LOW; i++) {
    pinMode(scl, OUTPUT);
    digitalWrite(scl, LOW);
    delayMicroseconds(5);
    pinMode(scl, INPUT_PULLUP);
    delayMicroseconds(5);
  }
  if (digitalRead(sda) == LOW || digitalRead(scl) == LOW) return false;

  // bounded wait for SCL to actually rise (clock stretch guard)
  auto sclHigh = [&](uint32_t us) {
    uint32_t t0 = micros();
    while (digitalRead(scl) == LOW) {
      if (micros() - t0 > us) return false;
      delayMicroseconds(2);
    }
    return true;
  };

  // START
  pinMode(sda, OUTPUT);
  digitalWrite(sda, LOW);
  delayMicroseconds(5);
  pinMode(scl, OUTPUT);
  digitalWrite(scl, LOW);
  delayMicroseconds(5);

  bool ack = false;
  uint8_t byte = addr << 1;
  for (int i = 7; i >= 0; i--) {
    bool bit = (byte >> i) & 1;
    if (bit) {
      pinMode(sda, INPUT_PULLUP);
    } else {
      pinMode(sda, OUTPUT);
      digitalWrite(sda, LOW);
    }
    delayMicroseconds(3);
    pinMode(scl, INPUT_PULLUP);
    if (!sclHigh(1000)) goto stop;
    delayMicroseconds(3);
    pinMode(scl, OUTPUT);
    digitalWrite(scl, LOW);
  }
  // release SDA, clock in the ACK bit
  pinMode(sda, INPUT_PULLUP);
  delayMicroseconds(3);
  pinMode(scl, INPUT_PULLUP);
  if (!sclHigh(1000)) goto stop;
  ack = digitalRead(sda) == LOW;
  delayMicroseconds(3);
  pinMode(scl, OUTPUT);
  digitalWrite(scl, LOW);

stop:
  // STOP: SDA low while SCL rises, then release SDA
  pinMode(sda, OUTPUT);
  digitalWrite(sda, LOW);
  delayMicroseconds(3);
  pinMode(scl, INPUT_PULLUP);
  delayMicroseconds(3);
  pinMode(sda, INPUT_PULLUP);
  delayMicroseconds(3);
  return ack;
}

void displayInit() {
  // Probe both pin orientations and both common SSD1306 addresses before
  // handing the pins to the Wire driver — a miswired display would
  // otherwise hang boot inside the first transaction.
  struct { uint8_t sda, scl; const char *note; } orientations[] = {
      {PIN_OLED_SDA, PIN_OLED_SCL, ""},
      {PIN_OLED_SCL, PIN_OLED_SDA, " (SDA/SCL crossed — labels or harness)"},
  };
  uint8_t addr = 0;
  uint8_t useSda = 0, useScl = 0;
  const char *note = "";
  for (auto &o : orientations) {
    if (i2cProbe(o.sda, o.scl, 0x3C)) {
      addr = 0x3C;
    } else if (i2cProbe(o.sda, o.scl, 0x3D)) {
      addr = 0x3D;
    } else {
      continue;
    }
    useSda = o.sda;
    useScl = o.scl;
    note = o.note;
    break;
  }

  if (!addr) {
    LOG("[display] no I2C device on %d/%d — check VDD=3V3, GND and the SDA/"
        "SCL wires; display disabled\n", PIN_OLED_SDA, PIN_OLED_SCL);
    ok = false;
    return;
  }

  Wire.begin(useSda, useScl);
  ok = oled.begin(SSD1306_SWITCHCAPVCC, addr);
  if (ok) {
    LOG("[display] SSD1306 at 0x%02X, sda=%d scl=%d%s\n", addr, useSda,
        useScl, note);
    oled.clearDisplay();
    oled.display();
    delay(100);
    oled.fillScreen(SSD1306_WHITE);
    oled.display();
    delay(500);
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);
    oled.println("esp-scrobbler");
    oled.display();
  } else {
    LOG("[display] probe found 0x%02X but init failed%s\n", addr, note);
  }
}

static void drawIdleAnimation() {
  frame++;

  // Pulsing "IDLE" text with breathing effect
  float breath = 0.5f + 0.5f * sinf(frame * 0.08f);
  int textBright = (int)(breath * 2);
  if (textBright > 1) {
    oled.setTextSize(2);
    oled.setCursor(40, 0);
    oled.print("IDLE");
  }

  // Animated waveform
  oled.setTextSize(1);
  for (int x = 0; x < 128; x += 2) {
    float phase = frame * 0.15f + x * 0.12f;
    int y = 28 + (int)(8.0f * sinf(phase) * sinf(phase * 0.7f + frame * 0.05f));
    oled.drawPixel(x, y, SSD1306_WHITE);
    oled.drawPixel(x, y + 1, SSD1306_WHITE);
  }

  // Scrolling dots pattern at bottom
  for (int i = 0; i < 16; i++) {
    int x = (i * 8 + frame) % 128;
    int y = 52 + (i % 3);
    oled.drawPixel(x, y, SSD1306_WHITE);
  }

  // Blinking "drop the needle" hint
  if ((frame / 30) % 3 != 0) {
    oled.setCursor(16, 42);
    oled.print("drop the needle");
  }
}

static void drawFingerprintingAnimation() {
  frame++;

  // Spinning fingerprint scanner
  float angle = frame * 0.2f;
  int cx = 64, cy = 28;
  int r = 12;

  // Outer ring
  for (int i = 0; i < 16; i++) {
    float a = angle + i * 0.39f;
    int x = cx + (int)(r * cosf(a));
    int y = cy + (int)(r * sinf(a));
    oled.drawPixel(x, y, SSD1306_WHITE);
  }

  // Inner pulse
  int innerR = 4 + (int)(4.0f * sinf(frame * 0.15f));
  for (int i = 0; i < 8; i++) {
    float a = i * 0.785f;
    int x = cx + (int)(innerR * cosf(a));
    int y = cy + (int)(innerR * sinf(a));
    oled.drawPixel(x, y, SSD1306_WHITE);
  }

  oled.setCursor(24, 48);
  oled.print("scanning...");
}

static void drawLookupAnimation() {
  frame++;

  // Pulsing network/search icon
  int cx = 64, cy = 24;

  // Expanding circles
  for (int ring = 0; ring < 3; ring++) {
    int r = 4 + ring * 5 + (int)(2.0f * sinf(frame * 0.2f + ring));
    for (int i = 0; i < 12; i++) {
      float a = i * 0.524f;
      int x = cx + (int)(r * cosf(a));
      int y = cy + (int)(r * sinf(a));
      if (x >= 0 && x < 128 && y >= 0 && y < 64)
        oled.drawPixel(x, y, SSD1306_WHITE);
    }
  }

  // Center dot
  oled.fillCircle(cx, cy, 2, SSD1306_WHITE);

  // Bouncing dots text
  oled.setCursor(20, 48);
  oled.print("looking up");
  int dots = (frame / 10) % 4;
  for (int i = 0; i < dots; i++) oled.print(".");
}

static void drawArmingAnimation() {
  frame++;

  // Rising bar animation
  int progress = (frame % 30);
  int h = (progress * 40) / 30;
  oled.fillRect(54, 48 - h, 20, h, SSD1306_WHITE);

  // Threshold line
  oled.drawFastHLine(0, 28, 128, SSD1306_WHITE);

  oled.setCursor(28, 52);
  oled.print("listening...");
}

void displayUpdate(const char *line1, const char *line2, const char *line3, float level) {
  if (!ok) return;
  oled.clearDisplay();

  if (strcmp(line1, "idle") == 0) {
    drawIdleAnimation();
  } else if (strcmp(line1, "fingerprinting") == 0) {
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println(line1);
    drawFingerprintingAnimation();
  } else if (strcmp(line1, "looking up") == 0) {
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println(line1);
    drawLookupAnimation();
  } else if (strcmp(line1, "arming") == 0) {
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println(line1);
    drawArmingAnimation();
  } else {
    // playing state - show track info
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println(line1);
    oled.setCursor(0, 16);
    oled.println(line2);
    oled.setCursor(0, 32);
    oled.println(line3);

    // VU bar with peak hold
    int w = (int)(level * 500.0f);
    if (w > 127) w = 127;
    oled.fillRect(0, 58, w, 4, SSD1306_WHITE);
    // Peak indicator
    static int peak = 0;
    if (w > peak) peak = w;
    else if (peak > 0) peak -= 1;
    if (peak > 0) oled.drawFastVLine(peak, 56, 6, SSD1306_WHITE);
  }

  oled.display();
}

#endif
