#pragma once

#include <stdint.h>

#include "mc/term/style.h"
#include "mc/text/str.h"
#include "mc/text/utf8.h"

// Screen is the picture to show, a grid of cells drawn from scratch every
// frame. screen_render compares it with what the terminal shows and writes
// only the cells that changed, the way btop draws.
typedef struct Screen Screen;

enum {
    ATTR_BOLD = 1 << 0,
    ATTR_DIM = 1 << 1,
    ATTR_ITALIC = 1 << 2,
    ATTR_UNDERLINE = 1 << 3,
    // The terminal's own foreground or background, for transparent
    // terminals; the cell's colour is then only a guess at it.
    ATTR_DEFAULT_FG = 1 << 4,
    ATTR_DEFAULT_BG = 1 << 5,
};

// Cell is one column of one row. A glyph of 0 is the right half of the wide
// glyph to its left. A character of several code points, such as a letter
// with combining marks or a joined emoji, has the first as its glyph and
// cluster as the screen's id for all of them; setting another glyph replaces
// it whole. link is 0, or what screen_link returned for the hyperlink the
// cell is part of. image is 0, or the picture tui_image_draw put there.
typedef struct Cell {
    uint32_t glyph;
    Rgb fg;
    Rgb bg;
    uint8_t attrs;
    uint8_t image;
    uint16_t link;
    uint16_t cluster;
} Cell;

typedef struct TuiSize {
    int width;
    int height;
} TuiSize;

// TuiImageKind is what a picture's data is and how the terminal gets it: a
// PNG file or RGB pixels, three bytes each in rows from the top, in kitty's
// graphics protocol; or a file of any format iTerm2 reads, in iTerm2's.
typedef enum TuiImageKind { TUI_IMAGE_PNG, TUI_IMAGE_RGB, TUI_IMAGE_ITERM2 } TuiImageKind;

// TuiImage is a picture. id, 1 or more, names it to the terminal, which other
// programs' pictures share, so pick it at random. size is in pixels. data is
// borrowed: it must be there at every screen_render until tui_image_forget.
// Kitty gets it once, and again when version changes, as for the next frame
// of an animation. z below 0 puts it under the text and the cells'
// backgrounds, in kitty's protocol: what is drawn on its cells after it shows
// over it, but blanks on the terminal's own background, which it would show
// through, still cut it. At 0, and always in iTerm2's, it is over the text.
typedef struct TuiImage {
    uint32_t id;
    TuiImageKind kind;
    TuiSize size;
    String data;
    uint64_t version;
    int z;
} TuiImage;

typedef struct Rect {
    int x;
    int y;
    int width;
    int height;
} Rect;

// rect_inner is rect without a border of one cell.
Rect rect_inner(Rect rect);
bool rect_contains(Rect rect, int x, int y);
// rect_intersect is the part of a and b in both, empty when they do not meet.
Rect rect_intersect(Rect a, Rect b);
// rect_inset is rect shrunk by cells on every side, no smaller than empty.
Rect rect_inset(Rect rect, int cells);
bool rect_is_empty(Rect rect);

// screen_create makes an empty screen that renders colours at depth; it
// owns its memory until screen_destroy.
Screen *screen_create(ColorDepth depth);
void screen_destroy(Screen *screen);
ColorDepth screen_depth(const Screen *screen);
// screen_set_depth renders colours at depth from now on. A new depth repaints
// every cell.
void screen_set_depth(Screen *screen, ColorDepth depth);
// screen_resize discards the picture; the next render repaints every cell.
void screen_resize(Screen *screen, int width, int height);
int screen_width(const Screen *screen);
int screen_height(const Screen *screen);
// screen_cell is nullptr outside the screen.
Cell *screen_cell(Screen *screen, int x, int y);
// screen_cell_text is the character in cell, empty for a right half. It is in
// buffer or the screen's own memory, until the next render.
String screen_cell_text(const Screen *screen, const Cell *cell, char buffer[UTF8_MAX_BYTES]);
// screen_paint fills rect with blanks on bg.
void screen_paint(Screen *screen, Rect rect, Rgb bg);
// screen_paint_default fills rect with blanks on the terminal's own
// background. bg stands in for it where a colour is needed: shading a cell
// shades the stand-in, which is then the cell's own colour.
void screen_paint_default(Screen *screen, Rect rect, Rgb bg);
// screen_glyph puts one glyph and keeps the background already there.
void screen_glyph(Screen *screen, int x, int y, uint32_t glyph, Rgb fg, uint8_t attrs);
// screen_text puts UTF-8 text from (x, y), at most max_columns wide, over
// the backgrounds already there, and returns the columns it took, which are
// unicode_width's.
int screen_text(Screen *screen, int x, int y, int max_columns, String text, Rgb fg, uint8_t attrs);
// screen_styled is screen_text for text styled with SGR sequences, such as
// what style_append, box_render and progress_append write: they set the
// colours, attributes and reverse video, and a reset goes back to fg and
// attrs over the backgrounds already there. An OSC 8 sequence makes the
// characters after it a hyperlink to its uri, as screen_link takes one, until
// one with an empty uri; a reset keeps the link. Other escape sequences are
// skipped.
int screen_styled(Screen *screen, int x, int y, int max_columns, String text, Rgb fg, uint8_t attrs);

// TextStyle is how screen_wrapped's text looks before its first SGR sequence
// and after a reset. ansi holds the 16 basic colours, as a theme picks them,
// or is nullptr for xterm's.
typedef struct TextStyle {
    Rgb fg;
    uint8_t attrs;
    const Rgb *ansi;
} TextStyle;

// screen_wrapped draws styled text, such as a line of a LogBuffer, as
// screen_styled does, but wraps it at rect's width and puts tab stops every
// eighth column. It skips the first skip_rows rows, draws at most rect.height
// and returns how many it drew.
int screen_wrapped(Screen *screen, Rect rect, int skip_rows, String text, TextStyle style);
// wrapped_rows is how many rows text takes wrapped at width.
int wrapped_rows(String text, int width);
// wrapped_end stores the row and column just after the last glyph of text
// wrapped at width, where a cursor at its end would be.
void wrapped_end(String text, int width, int *row, int *column);

// screen_link is the id that makes cells a hyperlink to uri, written as
// OSC 8, for screen_mark_link. It is 0, no link, for an empty uri, one over
// 2048 bytes or with a byte outside printable ASCII, and while the screen
// holds 1024 links.
// Ask for ids each frame: a render may forget the links no cell shows.
uint16_t screen_link(Screen *screen, String uri);
// screen_mark_link makes the cells in rect part of link, or of none for an
// id the screen does not hold; drawing a glyph over a cell takes it out
// again, so mark after drawing.
void screen_mark_link(Screen *screen, Rect rect, uint16_t link);

// screen_shade darkens every colour in rect, as under an overlay, the
// terminal's own as their stand-ins.
void screen_shade(Screen *screen, Rect rect, double factor);
// screen_fade mixes every colour in rect toward toward by t, in OKLab, as
// screen_shade does toward black, the terminal's own as their stand-ins;
// over a light background, fade toward it.
void screen_fade(Screen *screen, Rect rect, Rgb toward, double t);
// screen_render appends to out what brings the terminal from the last
// rendered picture to this one.
void screen_render(Screen *screen, StringBuilder *out);
// screen_invalidate makes the next render repaint every cell, for when the
// terminal's contents are unknown.
void screen_invalidate(Screen *screen);
