#pragma once

#include "mc/container/pool.h"
#include "mc/core/arena.h"
#include "tui/screen.h"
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
// TuiTheme is the colours libtui draws elements in: the screen and opaque
// elements on background, or on surface inside the presented modal, labels
// and titles in text, info in muted, and borders in border, lit toward focus
// and brighter on the focused element. faint, highlight and selection are for
// the application and the widgets: empty meters, keys in hints and the
// selected row.
typedef struct TuiTheme {
    Rgb background;
    Rgb surface;
    Rgb border;
    Rgb focus;
    Rgb text;
    Rgb muted;
    Rgb faint;
    Rgb highlight;
    Rgb selection;
} TuiTheme;

// tui_set_theme draws the tree in a copy of theme from the next frame, or in
// the terminal's own colours, as a new UI does, for nullptr. Without a theme,
// elements' own colours do not show and focus shows as a heavy border, as it
// does at COLOR_DEPTH_NONE.
void tui_set_theme(Tui *ui, const TuiTheme *theme);
// tui_set_time gives the UI the time animated elements show, in milliseconds
// from any fixed start; what changes with it paints again at the next frame.
void tui_set_time(Tui *ui, int64_t now_ms);
// tui_animating reports whether the last painted frame showed something that
// changes with time, so the host should set the time and frame again soon.
bool tui_animating(const Tui *ui);
// tui_root is the root, a column that fills the screen.
Element tui_root(const Tui *ui);

// tui_frame brings screen up to date with the tree: it lays out, orders and
// paints only what pending changes need, and returns whether it painted.
// A painted frame recomposes the whole screen; the caller then sends what
// screen_render writes. Temporary memory comes from scratch and is released.
bool tui_frame(Tui *ui, Arena *scratch, Screen *screen);
