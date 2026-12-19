#pragma once

#include "tui/tui.h"

// What the rest of libtui needs from focus.c.

// focus_repair moves focus that is no longer eligible.
void focus_repair(Tui *ui);
void focus_set(Tui *ui, Element element);
// focus_step moves focus to the next focusable element in tree order within
// the scope, or the previous one for a negative direction, wrapping around.
void focus_step(Tui *ui, int direction);
// focus_eligible reports whether element can take focus in the active scope.
bool focus_eligible(const Tui *ui, Element element);
