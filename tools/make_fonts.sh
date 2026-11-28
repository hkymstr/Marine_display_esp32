#!/usr/bin/env bash
# Generates the two large digit fonts used by the display.
# Requires: npm i -g lv_font_conv   and a Montserrat TTF (Google Fonts).
# Usage: tools/make_fonts.sh /path/to/Montserrat-SemiBold.ttf
set -euo pipefail

TTF="${1:-Montserrat-SemiBold.ttf}"
OUT="$(dirname "$0")/../n2k_compass_display"

# Glyphs: space ! " # $ % & ' ( ) * + , - . / 0-9 and the degree sign
RANGE="0x20-0x39,0xB0"

lv_font_conv --font "$TTF" -r "$RANGE" --size 72  --bpp 4 --format lvgl --lv-include lvgl.h -o "$OUT/font_big_72.c"
lv_font_conv --font "$TTF" -r "$RANGE" --size 110 --bpp 4 --format lvgl --lv-include lvgl.h -o "$OUT/font_huge_110.c"

echo "Fonts written to $OUT"
