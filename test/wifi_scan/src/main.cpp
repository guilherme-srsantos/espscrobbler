#include <Arduino.h>
#include <WiFi.h>

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== WiFi Scanner ===");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
}

void loop() {
  Serial.printf("\n[%lu] Scanning...\n", millis() / 1000);

  int n = WiFi.scanNetworks();
  if (n == WIFI_SCAN_FAILED) {
    Serial.println("Scan failed!");
    delay(5000);
    return;
  }

  Serial.printf("Found %d networks:\n", n);
  Serial.println(" SSID                           RSSI   Ch  Sec");
  Serial.println("------------------------------- ------ --- ---");
  for (int i = 0; i < n && i < 30; i++) {
    String ssid = WiFi.SSID(i);
    int rssi = WiFi.RSSI(i);
    int chan = WiFi.channel(i);
    bool enc = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;

    String pad = "                              ";
    int slen = ssid.length();
    if (slen > 30) {
      ssid = ssid.substring(0, 27) + "...";
      slen = 30;
    }
    ssid += pad.substring(slen, 30);

    char buf[64];
    snprintf(buf, sizeof(buf), "  %s %4d dBm  %3d  %s",
             ssid.c_str(), rssi, chan, enc ? "WPA" : "open");
    Serial.println(buf);
  }
  Serial.println("-------------------------------");

  WiFi.scanDelete();
  delay(10000);
}