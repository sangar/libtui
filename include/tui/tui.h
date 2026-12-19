#pragma once

#include "mc/container/pool.h"
#include "mc/core/arena.h"
#include "mc/term/input.h"
#include "mc/term/layout.h"
#include "mc/term/style.h"
#include "mc/text/str.h"
#include "tui/screen.h"
#include "tui/theme.h"

// Tui is one retained tree of elements with its focus and modal scope. It
// lives in the arena given to tui_create, and one thread owns it.
typedef struct Tui Tui;

// Canvas is in tui/canvas.h; ElementOps paints on one.
typedef struct Canvas Canvas;

// Element names one element of a Tui. The zero Element names none. A
// destroyed element's handle goes stale, and every function treats a stale
// handle as none.
typedef struct Element {
    Tui *owner;
    PoolHandle slot;
} Element;

// Work is what a change leaves to do before the next frame; each level
// includes the ones below it.
typedef enum Work { WORK_NONE, WORK_PAINT, WORK_ORDER, WORK_LAYOUT } Work;

// Length is how one axis of an element is sized: a fixed number of cells,
// its intrinsic size, or an equal share of the space its siblings leave.
// The zero Length is fill.
typedef enum LengthKind { LENGTH_FILL, LENGTH_FIT, LENGTH_CELLS } LengthKind;

typedef struct Length {
    LengthKind kind;
    int cells;
} Length;

Length tui_cells(int cells);
Length tui_fit(void);
Length tui_fill(void);

// TuiColor is an element's own colour; the zero TuiColor is the theme's.
typedef struct TuiColor {
    bool set;
    Rgb rgb;
} TuiColor;

TuiColor tui_rgb(Rgb rgb);

// Flow is the axis an element lays its relative children along.
typedef enum Flow { FLOW_COLUMN, FLOW_ROW } Flow;

// Position says whether an element takes a slot in its parent's flow, or is
// placed over the parent's content viewport by its anchors and takes none.
typedef enum Position { TUI_RELATIVE, TUI_ABSOLUTE } Position;

// ElementOps are a custom element's callbacks, each given the element's
// state. measure returns the content size without border and padding, paint
// draws the content, and event returns whether it consumed the event; mouse
// events arrive in the element's own coordinates, from its top-left corner.
// measure and paint must not change the tree.
typedef struct ElementOps {
    TuiSize (*measure)(const void *state);
    void (*paint)(Canvas *canvas, const void *state);
    bool (*event)(Element self, const Event *event, void *state);
} ElementOps;

// ElementSpec describes an element. ElementSpec spec = { 0 } is a
// transparent column that fills both axes, relative, at z 0.
//
// x and y offset the element from its slot or anchor. align_x and align_y
// anchor an absolute element in its parent's content viewport. z orders
// siblings for painting and hit testing, the later sibling on top of an equal
// one. An opaque element hides what lies under it; a transparent one only
// draws its border and content. A scroller clips its content and scrolls it
// vertically, with a thumb on its right border, if it has one, while not
// all of the content shows. A pass_through element is never the target of a pointer event.
// A positive shade scales the colours of what lies under the element by it,
// as screen_shade does, and a positive fade then mixes them toward tint by
// that much; at COLOR_DEPTH_NONE either dims them instead. text is a
// one-line label, and title and info go on the top border as draw_panel puts
// them, all three borrowed: keep them alive while the element shows them.
// title_color and info_color are theirs, the theme's text and muted by
// default. background is an opaque element's, the theme's by default, and
// border_color its border's. state is borrowed too.
typedef struct ElementSpec {
    Flow flow;
    Position position;
    int x;
    int y;
    Align align_x;
    Align align_y;
    Length width;
    Length height;
    BorderKind border;
    int padding;
    int z;
    bool hidden;
    bool opaque;
    bool focusable;
    bool scroller;
    bool pass_through;
    double shade;
    double fade;
    Rgb tint;
    String text;
    String title;
    String info;
    TuiColor title_color;
    TuiColor info_color;
    TuiColor background;
    TuiColor border_color;
    ElementOps ops;
    void *state;
} ElementSpec;

// tui_create makes a UI with one root element in arena; the arena owns it.
// depth is the screen's: at COLOR_DEPTH_NONE a backdrop dims instead of fading.
Tui *tui_create(Arena *arena, ColorDepth depth);
// tui_set_depth changes that depth, for an application that lets its user pick
// fewer colours; a session's screen follows at its next frame.
void tui_set_depth(Tui *ui, ColorDepth depth);
// tui_set_theme draws the tree in a copy of theme from the next frame, or in
// the terminal's own colours, as a new UI does, for nullptr. Without a theme,
// elements' own colours do not show and focus shows as a heavy border, as it
// does at COLOR_DEPTH_NONE.
void tui_set_theme(Tui *ui, const TuiTheme *theme);
// tui_set_time gives the UI the time animated elements show, in milliseconds
// from any fixed start; what changes with it paints again at the next frame.
void tui_set_time(Tui *ui, int64_t now_ms);
// tui_now_ms is that time, for a paint callback that shows or counts from it.
int64_t tui_now_ms(const Tui *ui);
// tui_animating reports whether the last painted frame showed something that
// changes with time, so the host should set the time and frame again soon.
bool tui_animating(const Tui *ui);
// tui_next_frame_ms is when what the last painted frame showed changes next,
// on tui_set_time's clock: the time given already for canvas_animate, the
// earliest given to canvas_animate_at, or INT64_MAX when nothing asks.
int64_t tui_next_frame_ms(const Tui *ui);
// tui_root is the root, a column that fills the screen.
Element tui_root(const Tui *ui);
