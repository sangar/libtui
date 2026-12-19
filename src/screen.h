#pragma once

#include <stdint.h>

#include "mc/core/arena.h"
#include "mc/text/str.h"
#include "tui/screen.h"

// What the rest of libtui needs from screen.c beyond tui/screen.h.

// screen_view makes screen_* calls count from (x, y), reach only clip and
// measure width by height, all in the grid's coordinates, while an element
// paints. screen_view_reset gives the whole grid back.
void screen_view(Screen *screen, int x, int y, int width, int height, Rect clip);
void screen_view_reset(Screen *screen);

// ImageSlot is a picture on a screen: rect, in the grid's coordinates, and
// the part of it, counted from rect's first row, that the cells show, as they
// are and as the terminal last got them.
typedef struct ImageSlot {
    TuiImage image; // id 0 for none
    Rect rect;
    Rect part;
    Rect shown_rect;
    Rect shown_part;
    uint64_t version; // the one the terminal has
    bool sent;        // kitty holds its data
    bool forgotten;
} ImageSlot;

typedef struct ImageSlots {
    ImageSlot items[64];
} ImageSlots;

ImageSlots *screen_images(Screen *screen);
// screen_mark_image makes the cells of rect that show blanks of the picture
// mark, takes it off those of before, its last rect in the grid, and returns
// rect in the grid.
Rect screen_mark_image(Screen *screen, Rect rect, Rect before, uint8_t mark);
void screen_unmark_image(Screen *screen, Rect on_grid, uint8_t mark);

// images_render appends what brings the terminal's pictures to what the cells
// show; repaint is for when what the terminal shows is unknown.
void images_render(Screen *screen, Arena *scratch, StringBuilder *out, bool repaint);
// images_forget makes the next render take every picture off the screen.
void images_forget(Screen *screen);
