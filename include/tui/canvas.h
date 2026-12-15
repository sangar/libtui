#pragma once

#include "mc/text/str.h"
#include "tui/tui.h"

// Canvas is what an element's paint callback draws on: its content viewport,
// with (0, 0) at its top-left, clipped to the part that shows. Nothing drawn
// lands outside the clip.
typedef struct Canvas Canvas;

// canvas_size is the size of the content viewport, clipped or not.
TuiSize canvas_size(const Canvas *canvas);
// canvas_screen is the screen under the canvas, for screen_* and draw_* calls
// while the paint callback runs: they count from the canvas's top-left, reach
// only the part that shows, and screen_width and screen_height are canvas_size's.
Screen *canvas_screen(Canvas *canvas);
// canvas_fill blanks rect on the terminal's own background.
void canvas_fill(Canvas *canvas, Rect rect);
// canvas_glyph puts one glyph at (x, y). A wide glyph shows only when both
// its columns are inside the clip.
void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, uint8_t attrs);
// canvas_text puts text, normalised to NFC, on one row from (x, y) and
// returns the columns it spans, shown or not.
int canvas_text(Canvas *canvas, int x, int y, String text, uint8_t attrs);
