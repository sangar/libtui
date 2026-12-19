#pragma once

#include "mc/core/error.h"
#include "tui/tui.h"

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
