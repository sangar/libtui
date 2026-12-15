#pragma once

#include "mc/core/error.h"
#include "mc/term/input.h"
#include "tui/tui.h"

// tui_dispatch routes one decoded event and returns whether anything took it.
//
// A pointer event goes to the topmost element under it that is not pass
// through, in the active scope, with geometry brought up to date first. A
// press focuses the nearest focusable element from the target up. The wheel
// scrolls the nearest scroller. Keys start at the focused element, or at the
// scope without focus. The event then bubbles up from the target to the scope
// until an element's event callback consumes it; that path is fixed before
// the first callback, so changes to the tree from a callback leave it be. An
// unconsumed Tab or Shift-Tab moves focus in tree order within the scope.
bool tui_dispatch(Tui *ui, Arena *scratch, const Event *event);

// element_focus focuses a visible, focusable element in the active scope. A
// stale handle is ERR_NOT_FOUND; any other element is ERR_INVALID_ARGUMENT.
[[nodiscard]] Error element_focus(Element element, Err *err);
// tui_focused is the focused element, or none. Focus that became hidden,
// detached or stale moves to the scope's first focusable element first.
Element tui_focused(Tui *ui);

// tui_present shows element as a modal: it saves the focus, limits keys,
// pointer events and Tab to element's subtree, and focuses its first
// focusable element. element must be attached, and only one modal shows at a
// time: anything else is ERR_INVALID_ARGUMENT, a stale handle ERR_NOT_FOUND.
[[nodiscard]] Error tui_present(Element element, Err *err);
// tui_dismiss hides the modal and restores the saved focus when it is still
// eligible. Without a modal it does nothing.
void tui_dismiss(Tui *ui);
// tui_presented is the modal that shows, or none.
Element tui_presented(const Tui *ui);
