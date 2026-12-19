#pragma once

#include "tui/screen.h"
#include "tui/tui.h"

// Pictures among the cells of a screen, on terminals that show them.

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
