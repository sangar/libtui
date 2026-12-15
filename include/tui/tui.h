#pragma once

#include "mc/container/pool.h"
#include "mc/core/arena.h"
#include "mc/term/screen.h"
#include "mc/term/style.h"

// Tui is one retained tree of elements with its focus and modal scope. It
// lives in the arena given to tui_create, and one thread owns it.
typedef struct Tui Tui;

typedef struct TuiSize {
    int width;
    int height;
} TuiSize;

// Element names one element of a Tui. The zero Element names none. A
// destroyed element's handle goes stale, and every function treats a stale
// handle as none.
typedef struct Element {
    Tui *owner;
    PoolHandle slot;
} Element;

// tui_create makes a UI with one root element in arena; the arena owns it.
// depth is the screen's: at COLOR_DEPTH_NONE a backdrop dims instead of fading.
Tui *tui_create(Arena *arena, ColorDepth depth);
// tui_root is the root, a column that fills the screen.
Element tui_root(const Tui *ui);

// tui_frame brings screen up to date with the tree: it lays out, orders and
// paints only what pending changes need, and returns whether it painted.
// A painted frame recomposes the whole screen; the caller then sends what
// screen_render writes. Temporary memory comes from scratch and is released.
bool tui_frame(Tui *ui, Arena *scratch, Screen *screen);
