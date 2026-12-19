#include "tui/focus.h"

#include "element.h"
#include "focus.h"
#include "tui.h"

static const Element NONE = { 0 };

bool focus_eligible(const Tui *ui, Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr && node->spec.focusable && node_shown(element) && element_within(element, tui_scope(ui));
}

void focus_set(Tui *ui, Element element)
{
    if (!element_equal(ui->focus, element)) {
        ui->focus = element;
        tui_mark(ui, WORK_PAINT);
    }
}

// first_focusable is the first focusable element of element's subtree in
// tree order, skipping hidden subtrees.
static Element first_focusable(Element element)
{
    const TuiNode *node = node_of(element);
    if (node == nullptr || node->spec.hidden) {
        return NONE;
    }
    if (node->spec.focusable) {
        return element;
    }
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        Element found = first_focusable(child);
        if (element_is_live(found)) {
            return found;
        }
    }
    return NONE;
}

void focus_repair(Tui *ui)
{
    if (!focus_eligible(ui, ui->focus)) {
        Element scope = tui_scope(ui);
        focus_set(ui, node_shown(scope) ? first_focusable(scope) : NONE);
    }
}

// TabWalk finds, in one pass in tree order, the focusable elements around current.
typedef struct {
    Element current;
    Element first;
    Element last;
    Element before;
    Element after;
    bool seen;
} TabWalk;

static void tab_walk(TabWalk *walk, Element element)
{
    const TuiNode *node = node_of(element);
    if (node->spec.hidden) {
        return;
    }
    if (node->spec.focusable) {
        if (!element_is_live(walk->first)) {
            walk->first = element;
        }
        if (element_equal(element, walk->current)) {
            walk->seen = true;
        } else if (!walk->seen) {
            walk->before = element;
        } else if (!element_is_live(walk->after)) {
            walk->after = element;
        }
        walk->last = element;
    }
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        tab_walk(walk, child);
    }
}

void focus_step(Tui *ui, int direction)
{
    TabWalk walk = { .current = ui->focus };
    tab_walk(&walk, tui_scope(ui));
    if (direction > 0) {
        focus_set(ui, element_is_live(walk.after) ? walk.after : walk.first);
    } else {
        focus_set(ui, element_is_live(walk.before) ? walk.before : walk.last);
    }
}

Error element_focus(Element element, Err *err)
{
    if (!element_is_live(element)) {
        return err_set(err, ERR_NOT_FOUND, "element_focus: the element is stale");
    }
    if (!focus_eligible(element.owner, element)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "element_focus: the element is not focusable, shown and in scope");
    }
    focus_set(element.owner, element);
    return ERR_OK;
}

Element tui_focused(Tui *ui)
{
    focus_repair(ui);
    return ui->focus;
}

Error tui_present(Element element, Err *err)
{
    if (!element_is_live(element)) {
        return err_set(err, ERR_NOT_FOUND, "tui_present: the element is stale");
    }
    Tui *ui = element.owner;
    if (element_is_live(ui->scope)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "tui_present: a modal already shows");
    }
    if (!node_attached(element)) {
        return err_set(err, ERR_INVALID_ARGUMENT, "tui_present: the element is detached");
    }
    ui->saved_focus = ui->focus;
    ui->scope = element;
    element_set_hidden(element, false);
    focus_set(ui, first_focusable(element));
    return ERR_OK;
}

void tui_dismiss(Tui *ui)
{
    if (ui->scope.owner == nullptr) {
        return;
    }
    element_set_hidden(ui->scope, true);
    ui->scope = NONE;
    focus_set(ui, ui->saved_focus);
    ui->saved_focus = NONE;
    focus_repair(ui);
}

Element tui_presented(const Tui *ui)
{
    return element_is_live(ui->scope) ? ui->scope : NONE;
}
