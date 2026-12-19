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
// canvas_animate asks for another frame: what this paint shows changes with
// time, so tui_animating reports true until a frame paints without asking.
// An element hidden or clipped out of view does not paint, and so stops asking.
void canvas_animate(const Canvas *canvas);
// canvas_animate_at asks for a frame once tui_set_time's clock reaches at_ms,
// for what changes in steps, such as a spinner or a count of seconds. The
// earliest time any element asks for counts, until the next frame.
void canvas_animate_at(const Canvas *canvas, int64_t at_ms);
// canvas_fill blanks rect on the background the element paints over: that of
// the nearest opaque element from it up, or the theme's, or without a theme
// the terminal's own.
void canvas_fill(Canvas *canvas, Rect rect);
// canvas_glyph puts one glyph at (x, y) in fg and attrs, as screen_glyph does;
// ATTR_DEFAULT_FG draws it in the terminal's own foreground. A wide glyph
// shows only when both its columns are inside the clip.
void canvas_glyph(Canvas *canvas, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs);
// canvas_text puts text, normalised to NFC, on one row from (x, y) as
// canvas_glyph does, and returns the columns it spans, shown or not.
int canvas_text(Canvas *canvas, int x, int y, String text, Rgb fg, uint8_t attrs);
// canvas_wrapped draws styled text as screen_wrapped does, skipping its first
// skip_rows rows, over the theme's text colour with its 16 basic colours, as
// a log view's lines are. It marks where search shows, ignoring case: in the
// highlight colour, or underlined where no colour shows. It returns the rows
// it drew.
int canvas_wrapped(Canvas *canvas, Rect rect, int skip_rows, String text, String search);
