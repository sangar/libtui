#pragma once

#include "mc/text/str.h"
#include "tui/screen.h"
#include "tui/tui.h"

// Pictures among the cells of a screen, on terminals that show them.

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

// tui_image_cells is how many cells of cell pixels show a picture of image
// pixels as large as fits in most cells, in its own shape as closely as whole
// cells allow.
TuiSize tui_image_cells(TuiSize image, TuiSize most, TuiSize cell);

// tui_image_draw shows image scaled to the cells of rect, over blanks on the
// backgrounds already there, and where it showed before no more. A part
// outside the view, or that something is drawn over later, does not show:
// kitty then shows the first whole rows of it that do, and iTerm2 nothing,
// as it cannot cut a picture. It is false when the screen already holds 64.
bool tui_image_draw(Screen *screen, Rect rect, TuiImage image);
// tui_image_forget takes the picture off the screen at the next render and
// lets the terminal free it, unless it is drawn again before that.
void tui_image_forget(Screen *screen, uint32_t id);
