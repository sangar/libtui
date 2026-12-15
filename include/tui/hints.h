#pragma once

#include "tui/layout.h"
#include "tui/tui.h"

// TuiHint is a key and what it does.
typedef struct TuiHint {
    String key;
    String label;
} TuiHint;

// tui_hints_create makes one line of hints laid out as spec says, each key
// bold in the theme's highlight and its label muted, two columns apart. The
// hints that do not fit are left out from the end. hints is borrowed: keep it
// alive while the element shows it.
Element tui_hints_create(Tui *ui, ElementSpec spec, const TuiHint *hints, size_t count);
// tui_hints_set shows other hints, borrowed as well.
void tui_hints_set(Element element, const TuiHint *hints, size_t count);
