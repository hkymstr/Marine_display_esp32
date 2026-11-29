// LVGL 8.4 configuration for signalk_display_43
// COPY THIS FILE TO:  Documents\Arduino\libraries\lv_conf.h
// (next to the "lvgl" folder, not inside it). Anything not set here uses LVGL defaults.

#if 1  /* enable content */
#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/* Color */
#define LV_COLOR_DEPTH     16
#define LV_COLOR_16_SWAP   0

/* Memory: use the system heap (PSRAM-backed on the ESP32-S3) */
#define LV_MEM_CUSTOM      1
#define LV_MEM_CUSTOM_INCLUDE <stdlib.h>
#define LV_MEM_CUSTOM_ALLOC   malloc
#define LV_MEM_CUSTOM_FREE    free
#define LV_MEM_CUSTOM_REALLOC realloc

/* Tick from Arduino millis() */
#define LV_TICK_CUSTOM     1
#define LV_TICK_CUSTOM_INCLUDE "Arduino.h"
#define LV_TICK_CUSTOM_SYS_TIME_EXPR (millis())

/* Use stdio printf so %f works in lv_label_set_text_fmt */
#define LV_SPRINTF_CUSTOM  1
#define LV_SPRINTF_INCLUDE <stdio.h>
#define lv_snprintf  snprintf
#define lv_vsnprintf vsnprintf

#define LV_DISP_DEF_REFR_PERIOD  20
#define LV_INDEV_DEF_READ_PERIOD 20

/* Fonts used by the sketch */
#define LV_FONT_MONTSERRAT_14  1
#define LV_FONT_MONTSERRAT_20  1
#define LV_FONT_MONTSERRAT_22  1
#define LV_FONT_MONTSERRAT_28  1
#define LV_FONT_MONTSERRAT_48  1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

/* Widgets used: label, btnmatrix (tabview), obj. Keep the defaults on. */
#define LV_USE_LOG 0

#endif /* LV_CONF_H */
#endif /* enable content */
