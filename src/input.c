#include "tui/input.h"

#include "element.h"
#include "focus.h"
#include "input.h"
#include "paint.h"
#include "tui.h"

static const Element NONE = { 0 };

bool key_is_char(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && !event->ctrl && !event->alt && event->codepoint == codepoint;
}

bool key_is_ctrl(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && event->ctrl && event->codepoint == codepoint;
}

// deliver offers event to target, then to each ancestor up to scope, until a
// callback consumes it. The path is fixed first, so a callback that changes
// the tree does not change who is asked next; an element it destroys is skipped.
static bool deliver(Arena *scratch, Element target, Element scope, const Event *event)
{
    ArenaMark mark = arena_mark(scratch);
    Element *path = nullptr;
    size_t capacity = 0;
    size_t count = 0;
    for (Element at = target; element_is_live(at); at = node_of(at)->parent) {
        path = arena_grow(scratch, path, &capacity, count, sizeof *path);
        path[count++] = at;
        if (element_equal(at, scope)) {
            break;
        }
    }
    bool consumed = false;
    for (size_t i = 0; i < count && !consumed; i++) {
        const TuiNode *node = node_of(path[i]);
        if (node == nullptr || node->spec.ops.event == nullptr) {
            continue;
        }
        Event local = *event;
        if (event->key == KEY_MOUSE) {
            local.x -= node->bounds.x;
            local.y -= node->bounds.y;
        }
        ElementOps ops = node->spec.ops;
        consumed = ops.event(path[i], &local, node->spec.state);
    }
    arena_release(mark);
    return consumed;
}

// hit_test is the topmost element in scope under (x, y) that is not pass through.
static Element hit_test(const Tui *ui, Element scope, int x, int y)
{
    for (size_t i = ui->order_count; i-- > 0;) {
        Element element = ui->order[i];
        const TuiNode *node = node_of(element);
        if (!node->spec.pass_through && rect_contains(node->clip, x, y) && element_within(element, scope)) {
            return element;
        }
    }
    return NONE;
}

// nearest is the first element from element up to scope that has focusable,
// or scroller when scroller is set.
static Element nearest(Element element, Element scope, bool scroller)
{
    for (Element at = element; element_is_live(at); at = node_of(at)->parent) {
        const TuiNode *node = node_of(at);
        if (scroller ? node->spec.scroller : node->spec.focusable) {
            return at;
        }
        if (element_equal(at, scope)) {
            break;
        }
    }
    return NONE;
}

static void scroll_by(Element scroller, int rows)
{
    const TuiNode *node = node_of(scroller);
    int furthest = node->content_height - node->viewport.height;
    int scroll = node->scroll + rows;
    scroll = scroll > furthest ? furthest : scroll;
    element_set_scroll(scroller, scroll < 0 ? 0 : scroll);
}

static bool dispatch_pointer(Tui *ui, Arena *scratch, const Event *event, Element scope)
{
    tui_refresh(ui, scratch);
    Element target = hit_test(ui, scope, event->x, event->y);
    if (!element_is_live(target)) {
        return false;
    }
    if (event->mouse == MOUSE_PRESS) {
        Element focusable = nearest(target, scope, false);
        if (element_is_live(focusable)) {
            focus_set(ui, focusable);
        }
    }
    bool wheel = event->mouse == MOUSE_WHEEL_UP || event->mouse == MOUSE_WHEEL_DOWN;
    if (!deliver(scratch, target, scope, event) && wheel) {
        Element scroller = nearest(target, scope, true);
        if (element_is_live(scroller)) {
            scroll_by(scroller, event->mouse == MOUSE_WHEEL_UP ? -1 : 1);
        }
    }
    return true;
}

bool tui_dispatch(Tui *ui, Arena *scratch, const Event *event)
{
    focus_repair(ui);
    Element scope = tui_scope(ui);
    if (event->key == KEY_MOUSE) {
        return dispatch_pointer(ui, scratch, event, scope);
    }
    Element start = element_is_live(ui->focus) ? ui->focus : scope;
    if (deliver(scratch, start, scope, event)) {
        return true;
    }
    if (event->key == KEY_TAB || event->key == KEY_BACKTAB) {
        focus_step(ui, event->key == KEY_TAB ? 1 : -1);
        return true;
    }
    return false;
}
