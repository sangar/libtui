#include "tui/element.h"

#include <assert.h>

#include "canvas.h"
#include "element.h"
#include "tui.h"
#include "mc/text/unicode.h"

static const Element NONE = { 0 };

Element element_create(Tui *ui, ElementSpec spec)
{
    assert(label_is_valid(spec.text) && label_is_valid(spec.title) && label_is_valid(spec.info));
    Element element = { ui, pool_alloc(ui->nodes) };
    node_of(element)->spec = spec;
    return element;
}

bool element_equal(Element a, Element b)
{
    return a.owner == b.owner && a.slot.index == b.slot.index && a.slot.generation == b.slot.generation;
}

bool element_is_live(Element element)
{
    return node_of(element) != nullptr;
}

Element element_parent(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr ? node->parent : NONE;
}

Element element_first_child(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr ? node->first_child : NONE;
}

Element element_next_sibling(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr ? node->next_sibling : NONE;
}

bool element_within(Element element, Element ancestor)
{
    for (Element at = element; element_is_live(at); at = node_of(at)->parent) {
        if (element_equal(at, ancestor)) {
            return true;
        }
    }
    return false;
}

bool node_attached(Element element)
{
    return element_is_live(element) && element_within(element, element.owner->root);
}

bool node_shown(Element element)
{
    for (Element at = element; element_is_live(at); at = node_of(at)->parent) {
        if (node_of(at)->spec.hidden) {
            return false;
        }
    }
    return node_attached(element);
}

// unlink_from_parent takes element out of its parent's children.
static void unlink_from_parent(Element element)
{
    TuiNode *node = node_of(element);
    TuiNode *parent = node_of(node->parent);
    if (parent == nullptr) {
        return;
    }
    Element previous = NONE;
    for (Element at = parent->first_child; !element_equal(at, element); at = node_of(at)->next_sibling) {
        previous = at;
    }
    if (element_is_live(previous)) {
        node_of(previous)->next_sibling = node->next_sibling;
    } else {
        parent->first_child = node->next_sibling;
    }
    if (element_equal(parent->last_child, element)) {
        parent->last_child = previous;
    }
    node->parent = NONE;
    node->next_sibling = NONE;
    tui_mark(element.owner, WORK_LAYOUT);
}

Error element_add(Element parent, Element child, Err *err)
{
    TuiNode *parent_node = node_of(parent);
    TuiNode *child_node = node_of(child);
    if (parent_node == nullptr || child_node == nullptr) {
        return err_set(err, ERR_NOT_FOUND, "element_add: the %s is stale", parent_node == nullptr ? "parent" : "child");
    }
    if (parent.owner != child.owner) {
        return err_set(err, ERR_INVALID_ARGUMENT, "element_add: the elements belong to two UIs");
    }
    if (element_equal(child, child.owner->root)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "element_add: the root cannot be a child");
    }
    if (element_within(parent, child)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "element_add: the parent is inside the child");
    }
    if (element_equal(child_node->parent, parent)) {
        return ERR_OK;
    }
    unlink_from_parent(child);
    if (element_is_live(parent_node->last_child)) {
        node_of(parent_node->last_child)->next_sibling = child;
    } else {
        parent_node->first_child = child;
    }
    parent_node->last_child = child;
    child_node->parent = parent;
    tui_mark(parent.owner, WORK_LAYOUT);
    return ERR_OK;
}

void element_detach(Element element)
{
    if (!element_is_live(element)) {
        return;
    }
    assert(!element_equal(element, element.owner->root));
    unlink_from_parent(element);
}

static void free_subtree(Element element)
{
    Element child = node_of(element)->first_child;
    while (element_is_live(child)) {
        Element next = node_of(child)->next_sibling;
        free_subtree(child);
        child = next;
    }
    pool_free(element.owner->nodes, element.slot);
}

void element_destroy(Element element)
{
    if (!element_is_live(element)) {
        return;
    }
    element_detach(element);
    free_subtree(element);
}

void element_set_frame(Element element, Rect frame)
{
    TuiNode *node = node_of(element);
    if (node == nullptr || element_equal(element, element.owner->root)) {
        return;
    }
    ElementSpec *spec = &node->spec;
    Length width = tui_cells(frame.width);
    Length height = tui_cells(frame.height);
    if (spec->position == TUI_ABSOLUTE && spec->align_x == ALIGN_START && spec->align_y == ALIGN_START &&
        spec->x == frame.x && spec->y == frame.y &&
        spec->width.kind == LENGTH_CELLS && spec->width.cells == width.cells &&
        spec->height.kind == LENGTH_CELLS && spec->height.cells == height.cells) {
        return;
    }
    spec->position = TUI_ABSOLUTE;
    spec->align_x = ALIGN_START;
    spec->align_y = ALIGN_START;
    spec->x = frame.x;
    spec->y = frame.y;
    spec->width = width;
    spec->height = height;
    tui_mark(element.owner, WORK_LAYOUT);
}

void element_set_offset(Element element, int x, int y)
{
    TuiNode *node = node_of(element);
    if (node != nullptr && (node->spec.x != x || node->spec.y != y)) {
        node->spec.x = x;
        node->spec.y = y;
        tui_mark(element.owner, WORK_LAYOUT);
    }
}

void element_set_z(Element element, int z)
{
    TuiNode *node = node_of(element);
    if (node != nullptr && node->spec.z != z) {
        node->spec.z = z;
        tui_mark(element.owner, WORK_ORDER);
    }
}

int element_z(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr ? node->spec.z : 0;
}

void element_set_hidden(Element element, bool hidden)
{
    TuiNode *node = node_of(element);
    if (node != nullptr && node->spec.hidden != hidden) {
        node->spec.hidden = hidden;
        tui_mark(element.owner, WORK_LAYOUT);
    }
}

bool element_hidden(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr && node->spec.hidden;
}

Error element_set_text(Element element, String text, Err *err)
{
    TuiNode *node = node_of(element);
    if (node == nullptr) {
        return err_set(err, ERR_NOT_FOUND, "element_set_text: the element is stale");
    }
    if (!label_is_valid(text)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "element_set_text: a label must be UTF-8 without controls");
    }
    String old = node->spec.text;
    // The new bytes replace the old even when equal: the caller may free the old.
    node->spec.text = text;
    if (!str_equal(old, text)) {
        tui_mark(element.owner, unicode_width(old) == unicode_width(text) ? WORK_PAINT : WORK_LAYOUT);
    }
    return ERR_OK;
}

static bool color_equal(TuiColor a, TuiColor b)
{
    return a.set == b.set && (!a.set || rgb_equal(a.rgb, b.rgb));
}

// set_words replaces words and color, the bytes even when equal: the caller
// may free the old ones.
static void set_words(Element element, String *words, TuiColor *color, String new_words, TuiColor new_color)
{
    assert(label_is_valid(new_words));
    bool same = str_equal(*words, new_words) && color_equal(*color, new_color);
    *words = new_words;
    *color = new_color;
    if (!same) {
        tui_mark(element.owner, WORK_PAINT);
    }
}

void element_set_title(Element element, String title, TuiColor color)
{
    TuiNode *node = node_of(element);
    if (node != nullptr) {
        set_words(element, &node->spec.title, &node->spec.title_color, title, color);
    }
}

void element_set_info(Element element, String info, TuiColor color)
{
    TuiNode *node = node_of(element);
    if (node != nullptr) {
        set_words(element, &node->spec.info, &node->spec.info_color, info, color);
    }
}

void element_set_border_color(Element element, TuiColor color)
{
    TuiNode *node = node_of(element);
    if (node != nullptr && !color_equal(node->spec.border_color, color)) {
        node->spec.border_color = color;
        tui_mark(element.owner, WORK_PAINT);
    }
}

void element_set_scroll(Element element, int y)
{
    TuiNode *node = node_of(element);
    if (node != nullptr && node->scroll != y) {
        node->scroll = y;
        tui_mark(element.owner, WORK_ORDER);
    }
}

int element_scroll(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr ? node->scroll : 0;
}

void element_invalidate(Element element, Work work)
{
    if (element_is_live(element)) {
        tui_mark(element.owner, work);
    }
}
