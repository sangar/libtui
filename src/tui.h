#pragma once

#include "tui/tui.h"

// What the rest of libtui needs from tui.c beyond tui/tui.h: the tree's
// state and the nodes it keeps.

// TuiNode is an element's state. Its children keep insertion order, which
// layout and Tab follow; painting sorts a copy by z.
typedef struct TuiNode {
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
} TuiNode;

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

// node_of is the element's node, or nullptr for a stale or zero handle. It
// is valid until the next element_create.
TuiNode *node_of(Element element);
void tui_mark(Tui *ui, Work work);

// tui_scope is the presented modal, or the root.
Element tui_scope(const Tui *ui);
