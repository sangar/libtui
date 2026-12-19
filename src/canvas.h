#pragma once

#include <stdint.h>

#include "tui/canvas.h"
#include "tui/tui.h"

// What the rest of libtui needs from canvas.c beyond tui/canvas.h.

// Canvas is the element's content area, or a part of it, on the screen.
struct Canvas {
    Screen *screen;
    Arena *scratch;
    Element element;
    Rect area;           // on the screen
    Rect clip;           // the part of area that shows
    TuiColor background; // what the element paints over
};

// canvas_enter views the screen through canvas, for drawing in its coordinates.
void canvas_enter(const Canvas *canvas);
// canvas_part is the part rect of canvas, in its coordinates, as a canvas of its own.
Canvas canvas_part(const Canvas *canvas, Rect rect);

// The stand-ins for the terminal's own colours, where a colour is needed,
// such as when a backdrop fades them.
extern const Rgb TUI_INK;
extern const Rgb TUI_PAPER;

// Brush is a colour to draw in with the attributes it needs.
typedef struct Brush {
    Rgb fg;
    uint8_t attrs;
} Brush;

// tui_brush is color, one of the theme's, or without a theme the terminal's own
// foreground.
Brush tui_brush(const Tui *ui, Rgb color);

// fill_blank blanks rect on background, the theme's for the zero TuiColor, or
// without a theme the terminal's own.
void fill_blank(const Tui *ui, Screen *screen, Rect rect, TuiColor background);

// is_control reports whether codepoint is a C0 or C1 control, or delete.
bool is_control(uint32_t codepoint);
// label_is_valid reports whether text can be a label: UTF-8 without controls.
bool label_is_valid(String text);
// label_width is the width of text in NFC.
int label_width(Arena *scratch, String text);
