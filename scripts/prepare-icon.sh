#!/bin/bash
#
# prepare-icon.sh — собрать иконки приложения ysync (BMP для лаунчера PocketBook).
#
# Из векторных исходников делаем пару растровых иконок в формате системной
# темы Line (так выглядят «родные» плитки приложений на читалке):
#
#   build/ysync.bmp    — обычная иконка (чёрный рисунок на белом);
#   build/ysync_f.bmp  — «нажатая» (белый рисунок по чёрному кругу).
#
# Формат (по требованию прошивки, см. MobileRead «Pocketbook Configuration»):
#   Windows BMP, не больше 128x128, 8 бит на пиксель с палитрой,
#   без сжатия. Размер берём 122x122 — ровно как у иконок темы.
#
# Инструменты:
#   rsvg-convert (librsvg) — SVG -> PNG (в поток);
#   magick (ImageMagick)   — PNG -> 8bpp палитровый BMP.
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="$PROJECT_DIR/build"
SIZE="${ICON_SIZE:-122}"

mkdir -p "$OUT_DIR"

render() {   # render <svg> <bmp>
    local svg="$1" bmp="$2"
    rsvg-convert -w "$SIZE" -h "$SIZE" "$svg" \
        | magick - -background white -flatten -colorspace Gray \
                 -type Palette -depth 8 -compress None "BMP3:$bmp"
}

render "$PROJECT_DIR/icon/ysync.svg"   "$OUT_DIR/ysync.bmp"
render "$PROJECT_DIR/icon/ysync_f.svg" "$OUT_DIR/ysync_f.bmp"

# Лаунчер понимает и 24-битный BMP, но формат темы — 8bpp с палитрой;
# при сборке без ImageMagick просто предупредим и оставим как есть.
echo "Готово: $OUT_DIR/ysync.bmp, $OUT_DIR/ysync_f.bmp"
file "$OUT_DIR/ysync.bmp" "$OUT_DIR/ysync_f.bmp" 2>/dev/null || true
