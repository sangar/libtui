#pragma once

#include <stddef.h>

#include "mc/core/arena.h"
#include "tui/screen.h"
#include "tui/tui.h"

// What the rest of libtui needs from paint.c.

// tui_refresh brings geometry and order up to date without painting.
void tui_refresh(Tui *ui, Arena *scratch);

// draw_thumb puts a scrollbar thumb on the right border of element, if it
// has one, where it shows, for a view of visible items out of total starting at first.
void draw_thumb(Screen *screen, Element element, size_t first, size_t visible, size_t total);
