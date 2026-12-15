#pragma once

#include "mc/term/input.h"
#include "mc/term/layout.h"
#include "tui/canvas.h"
#include "tui/tui.h"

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

// element_frame is the element's rectangle in its parent's content
// coordinates, border and padding included, as of the last layout.
Rect element_frame(Element element);
// element_bounds is where the element is on the screen, as of the last
// frame or pointer event.
Rect element_bounds(Element element);
