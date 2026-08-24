#pragma once

#ifdef ARDUINO
#include <Arduino.h>
#define LOG(...) Serial.printf(__VA_ARGS__)
#else
#include <stdio.h>
#define LOG(...) printf(__VA_ARGS__)
#endif
