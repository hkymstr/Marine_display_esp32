// Shared types. Kept in a header so the Arduino IDE's auto-generated
// function prototypes (inserted near the top of the .ino) can see them.
#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include <math.h>

// A value from the bus/server, with the time it arrived (stale after 5 s)
struct Val {
  double v = NAN; uint32_t t = 0;
  bool ok() const { return !isnan(v) && (millis() - t) < 5000; }
};

// One readout tile on screen
struct Tile { lv_obj_t *box, *title, *val, *unit; };
