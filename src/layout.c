#include "tui/layout.h"

#include "internal.h"

static const Rect NO_RECT = { 0 };

static int max_int(int a, int b)
{
    return a > b ? a : b;
}

static int min_int(int a, int b)
{
    return a < b ? a : b;
}

Length tui_cells(int cells)
{
    return (Length){ .kind = LENGTH_CELLS, .cells = max_int(cells, 0) };
}

Length tui_fit(void)
{
    return (Length){ .kind = LENGTH_FIT };
}

Length tui_fill(void)
{
    return (Length){ .kind = LENGTH_FILL };
}

Rect rect_intersect(Rect a, Rect b)
{
    int x = max_int(a.x, b.x);
    int y = max_int(a.y, b.y);
    int right = min_int(a.x + a.width, b.x + b.width);
    int bottom = min_int(a.y + a.height, b.y + b.height);
    return (Rect){ x, y, max_int(right - x, 0), max_int(bottom - y, 0) };
}

Rect rect_inset(Rect rect, int cells)
{
    return (Rect){ rect.x + cells, rect.y + cells, max_int(rect.width - 2 * cells, 0),
                   max_int(rect.height - 2 * cells, 0) };
}

bool rect_is_empty(Rect rect)
{
    return rect.width <= 0 || rect.height <= 0;
}

int node_inset(const Node *node)
{
    return (node->spec.border != BORDER_NONE ? 1 : 0) + max_int(node->spec.padding, 0);
}

Rect element_frame(Element element)
{
    const Node *node = node_of(element);
    return node != nullptr ? node->frame : NO_RECT;
}

Rect element_bounds(Element element)
{
    const Node *node = node_of(element);
    return node != nullptr ? node->bounds : NO_RECT;
}

// resolve is the cells length takes, given the element's intrinsic size and
// the space a fill gets.
static int resolve(Length length, int intrinsic, int fill)
{
    switch (length.kind) {
    case LENGTH_CELLS:
        return length.cells;
    case LENGTH_FIT:
        return intrinsic;
    case LENGTH_FILL:
        return fill;
    }
    return 0;
}

// measure stores the intrinsic size of element and its subtree, from the
// leaves up. A fill axis measures as its intrinsic size, so measuring never
// depends on the space the parent gets.
static TuiSize measure(Arena *scratch, Element element)
{
    Node *node = node_of(element);
    const ElementSpec *spec = &node->spec;
    TuiSize content = { 0 };
    if (spec->ops.measure != nullptr) {
        content = spec->ops.measure(spec->state);
    } else if (spec->text.len > 0) {
        content = (TuiSize){ label_width(scratch, spec->text), 1 };
    }
    TuiSize flow = { 0 };
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        const Node *child_node = node_of(child);
        if (child_node->spec.hidden) {
            continue;
        }
        TuiSize size = measure(scratch, child);
        if (child_node->spec.position == TUI_ABSOLUTE) {
            continue;
        }
        if (spec->flow == FLOW_ROW) {
            flow = (TuiSize){ flow.width + size.width, max_int(flow.height, size.height) };
        } else {
            flow = (TuiSize){ max_int(flow.width, size.width), flow.height + size.height };
        }
    }
    int insets = 2 * node_inset(node);
    int width = max_int(content.width, flow.width) + insets;
    int height = max_int(content.height, flow.height) + insets;
    node->measured = (TuiSize){ resolve(spec->width, width, width), resolve(spec->height, height, height) };
    return node->measured;
}

static int anchor(Align align, int available, int size)
{
    switch (align) {
    case ALIGN_START:
        return 0;
    case ALIGN_CENTER:
        return (available - size) / 2;
    case ALIGN_END:
        return available - size;
    }
    return 0;
}

static Rect place_absolute(const Node *node, TuiSize area)
{
    int width = resolve(node->spec.width, node->measured.width, area.width);
    int height = resolve(node->spec.height, node->measured.height, area.height);
    return (Rect){ anchor(node->spec.align_x, area.width, width) + node->spec.x,
                   anchor(node->spec.align_y, area.height, height) + node->spec.y, width, height };
}

// arrange gives element its frame and lays its children out in its content
// area, from the root down. Fixed and fit children take their size first;
// fill children share what is left, the spare cells going to the earlier ones.
static void arrange(Element element, Rect frame)
{
    Node *node = node_of(element);
    node->frame = frame;
    int inset = node_inset(node);
    TuiSize area = { max_int(frame.width - 2 * inset, 0), max_int(frame.height - 2 * inset, 0) };
    bool row = node->spec.flow == FLOW_ROW;

    int reserved = 0;
    int fills = 0;
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        const Node *c = node_of(child);
        if (c->spec.hidden || c->spec.position == TUI_ABSOLUTE) {
            continue;
        }
        if ((row ? c->spec.width : c->spec.height).kind == LENGTH_FILL) {
            fills++;
        } else {
            reserved += row ? c->measured.width : c->measured.height;
        }
    }
    int spare = max_int((row ? area.width : area.height) - reserved, 0);

    int cursor = 0;
    int fill_index = 0;
    node->content_height = 0;
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        const Node *c = node_of(child);
        if (c->spec.hidden) {
            continue;
        }
        if (c->spec.position == TUI_ABSOLUTE) {
            arrange(child, place_absolute(c, area));
            continue;
        }
        int share = fills > 0 ? spare / fills + (fill_index < spare % fills ? 1 : 0) : 0;
        Length main = row ? c->spec.width : c->spec.height;
        Length cross = row ? c->spec.height : c->spec.width;
        int along = resolve(main, row ? c->measured.width : c->measured.height, share);
        int across = resolve(cross, row ? c->measured.height : c->measured.width, row ? area.height : area.width);
        fill_index += main.kind == LENGTH_FILL ? 1 : 0;
        Rect slot = row ? (Rect){ cursor, 0, along, across } : (Rect){ 0, cursor, across, along };
        slot.x += c->spec.x;
        slot.y += c->spec.y;
        cursor += along;
        node->content_height = max_int(node->content_height, slot.y + slot.height);
        arrange(child, slot);
    }
}

void layout_update(Tui *ui, Arena *scratch, TuiSize size)
{
    ArenaMark mark = arena_mark(scratch);
    measure(scratch, ui->root);
    arena_release(mark);
    arrange(ui->root, (Rect){ 0, 0, size.width, size.height });
}

// project places element on the screen inside parent, which is nullptr for
// the root. The frame stays as laid out; a scrolled parent moves it.
static void project(Element element, const Node *parent)
{
    Node *node = node_of(element);
    if (node->spec.hidden) {
        return;
    }
    if (parent == nullptr) {
        node->bounds = node->frame;
        node->clip = node->frame;
    } else {
        node->bounds = (Rect){ parent->viewport.x + node->frame.x, parent->viewport.y + node->frame.y - parent->scroll,
                               node->frame.width, node->frame.height };
        node->clip = rect_intersect(rect_intersect(parent->clip, parent->viewport), node->bounds);
    }
    node->viewport = rect_inset(node->bounds, node_inset(node));
    int furthest = node->spec.scroller ? max_int(node->content_height - node->viewport.height, 0) : 0;
    node->scroll = min_int(max_int(node->scroll, 0), furthest);
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        project(child, node);
    }
}

void layout_project(Tui *ui)
{
    project(ui->root, nullptr);
}
