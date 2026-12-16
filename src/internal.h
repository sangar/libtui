#pragma once

// What libtui's modules share and its users do not see.

#include "tui/canvas.h"
#include "tui/element.h"
#include "tui/image.h"
#include "tui/layout.h"
#include "tui/tui.h"

// Node is an element's state. Its children keep insertion order, which
// layout and Tab follow; painting sorts a copy by z.
typedef struct Node {
    Element parent;
    Element first_child;
    Element last_child;
    Element next_sibling;
    ElementSpec spec;
    // Set by layout: the intrinsic size, border and padding included; the
    // frame in parent content coordinates; the bottom of the flow children.
    TuiSize measured;
    Rect frame;
    int content_height;
    // Set by projection, in screen coordinates: bounds is the frame on the
    // screen, clip the part of it that shows and viewport the content area.
    Rect bounds;
    Rect clip;
    Rect viewport;
    int scroll;
} Node;

struct Tui {
    Arena *arena;
    Pool *nodes;
    Element root;
    ColorDepth depth;
    Work pending;
    TuiSize size; // the screen as of the last layout
    // order is every shown element, back to front: painted forward, hit tested backward.
    Element *order;
    size_t order_count;
    size_t order_capacity;
    TuiTheme theme;
    bool themed;
    int64_t now_ms;
    int64_t next_frame_ms; // when what the last painted frame showed changes next, or INT64_MAX
    Element focus;
    Element scope;       // the presented modal, or none
    Element saved_focus; // focus before the modal
};

// Canvas is the element's content area, or a part of it, on the screen.
struct Canvas {
    Screen *screen;
    Arena *scratch;
    Element element;
    Rect area;           // on the screen
    Rect clip;           // the part of area that shows
    TuiColor background; // what the element paints over
};

// canvas_enter views the screen through canvas, for drawing in its coordinates.
void canvas_enter(const Canvas *canvas);
// canvas_part is the part rect of canvas, in its coordinates, as a canvas of its own.
Canvas canvas_part(const Canvas *canvas, Rect rect);

// screen_view makes screen_* calls count from (x, y), reach only clip and
// measure width by height, all in the grid's coordinates, while an element
// paints. screen_view_reset gives the whole grid back.
void screen_view(Screen *screen, int x, int y, int width, int height, Rect clip);
void screen_view_reset(Screen *screen);

// The stand-ins for the terminal's own colours, where a colour is needed,
// such as when a backdrop fades them.
extern const Rgb TUI_INK;
extern const Rgb TUI_PAPER;

// Brush is a colour to draw in with the attributes it needs.
typedef struct Brush {
    Rgb fg;
    uint8_t attrs;
} Brush;

// tui_brush is color, one of the theme's, or without a theme the terminal's own
// foreground.
Brush tui_brush(const Tui *ui, Rgb color);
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
// images_resolve finds what the cells show of each picture, before they are
// rendered, and images_render appends what brings the terminal's to that,
// after; repaint is for when what the terminal shows is unknown.
void images_resolve(Screen *screen);
void images_render(Screen *screen, Arena *scratch, StringBuilder *out, bool repaint);
// images_forget makes the next render take every picture off the screen.
void images_forget(Screen *screen);

// draw_thumb puts a scrollbar thumb on the right border of element, if it
// has one, where it shows, for a view of visible items out of total starting at first.
void draw_thumb(Screen *screen, Element element, size_t first, size_t visible, size_t total);

// node_of is the element's node, or nullptr for a stale or zero handle. It
// is valid until the next element_create.
Node *node_of(Element element);
void tui_mark(Tui *ui, Work work);
int node_inset(const Node *node);
// node_shown reports whether element and its ancestors are visible and it is
// attached to the root.
bool node_shown(Element element);
bool node_attached(Element element);
// element_within reports whether element is ancestor or inside it.
bool element_within(Element element, Element ancestor);
// tui_scope is the presented modal, or the root.
Element tui_scope(const Tui *ui);

// key_is_char and key_is_ctrl report whether event is codepoint typed alone,
// or with Ctrl.
bool key_is_char(const Event *event, uint32_t codepoint);
bool key_is_ctrl(const Event *event, uint32_t codepoint);

// is_control reports whether codepoint is a C0 or C1 control, or delete.
bool is_control(uint32_t codepoint);
// label_is_valid reports whether text can be a label: UTF-8 without controls.
bool label_is_valid(String text);
// label_width is the width of text in NFC.
int label_width(Arena *scratch, String text);
// fill_blank blanks rect on background, the theme's for the zero TuiColor, or
// without a theme the terminal's own.
void fill_blank(const Tui *ui, Screen *screen, Rect rect, TuiColor background);

// layout_update measures and arranges the tree for size.
void layout_update(Tui *ui, Arena *scratch, TuiSize size);
// layout_project computes bounds, clip and viewport, and clamps scrolling.
void layout_project(Tui *ui);
// tui_refresh brings geometry and order up to date without painting.
void tui_refresh(Tui *ui, Arena *scratch);
// focus_repair moves focus that is no longer eligible.
void focus_repair(Tui *ui);
void focus_set(Tui *ui, Element element);
// focus_step moves focus to the next focusable element in tree order within
// the scope, or the previous one for a negative direction, wrapping around.
void focus_step(Tui *ui, int direction);
// focus_eligible reports whether element can take focus in the active scope.
bool focus_eligible(const Tui *ui, Element element);
