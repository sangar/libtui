#pragma once

#include "mc/core/arena.h"
#include "tui/screen.h"
#include "tui/tui.h"

// tui_frame brings screen up to date with the tree: it lays out, orders and
// paints only what pending changes need, and returns whether it painted.
// A painted frame recomposes the whole screen; the caller then sends what
// screen_render writes. Temporary memory comes from scratch and is released.
bool tui_frame(Tui *ui, Arena *scratch, Screen *screen);
