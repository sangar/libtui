#pragma once

#include "tui/layout.h"
#include "tui/tui.h"

enum {
    TUI_TOAST_MS = 2600, // how long a toast shows
    TUI_TOAST_BYTES = 256,
};

// tui_toast_create makes a toast: a note in a small panel at the bottom right
// of its parent's content, which fades in when shown and out again
// TUI_TOAST_MS later, by tui_set_time's clock. Pointer events pass through it.
Element tui_toast_create(Tui *ui);
// tui_toast_show shows a copy of text, cut to TUI_TOAST_BYTES, from now on.
void tui_toast_show(Element toast, String text);
