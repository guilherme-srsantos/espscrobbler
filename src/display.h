#pragma once

#include <Arduino.h>

#ifdef ENABLE_DISPLAY
void displayInit();
void displayUpdate(const char *line1, const char *line2, const char *line3, float level);
#endif
