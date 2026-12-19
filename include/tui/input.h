#pragma once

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
