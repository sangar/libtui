#pragma once

#include "mc/term/input.h"
#include "tui/layout.h"
#include "tui/tui.h"

// TuiDialogSpec describes a dialog: its panel's title, info and size, how
// much of their colour what lies under keeps, 0.35 for 0, and event, which
// hears first the keys and pointer events that reach the panel. state is
// borrowed and passed to event.
typedef struct TuiDialogSpec {
    String title;
    String info;
    Length width;
    Length height;
    double shade;
    bool (*event)(Element dialog, const Event *event, void *state);
    void *state;
} TuiDialogSpec;

// tui_dialog_create makes a hidden dialog: a backdrop over its parent's
// content that shades what lies under it, holding a centred, focusable panel
// with a border and a padding of one. Add it where it should cover, put its
// contents in tui_dialog_panel, and show it with tui_present. Escape, unless
// event takes it, dismisses it.
Element tui_dialog_create(Tui *ui, TuiDialogSpec spec);
// tui_dialog_panel is the dialog's panel, or none for another element.
Element tui_dialog_panel(Element dialog);
