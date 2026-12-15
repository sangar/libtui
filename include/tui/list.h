#pragma once

#include "tui/canvas.h"
#include "tui/layout.h"
#include "tui/tui.h"

// TuiListSpec describes a list's rows. paint_row paints row on a canvas one
// row high whose first column holds the selection marker; the selected row
// shows over the selection bar. paint_header, when set, paints a row that
// stays at the top. changed hears when the user moves the selection, and
// activate when they press Enter or click the selected row. state is
// borrowed and passed to each.
typedef struct TuiListSpec {
    size_t count;
    void (*paint_row)(Canvas *canvas, size_t row, bool selected, const void *state);
    void (*paint_header)(Canvas *canvas, const void *state);
    void (*changed)(Element list, size_t row, void *state);
    void (*activate)(Element list, size_t row, void *state);
    void *state;
} TuiListSpec;

// tui_list_create makes a focusable list laid out and framed as spec says,
// whose ops and state are the list's own. It shows the rows that fit, keeps
// the selection among them and, on a border, a thumb for where they are. It
// takes libmc list_handle's keys: the arrows, j and k, ctrl-n and ctrl-p,
// home and end, g and G, and page up and down move the selection; Enter
// activates. A click selects a row and the wheel moves the selection.
Element tui_list_create(Tui *ui, ElementSpec spec, TuiListSpec list);
// tui_list_set_count changes the number of rows, keeping the selection on one.
void tui_list_set_count(Element list, size_t count);
size_t tui_list_selected(Element list);
// tui_list_select selects row, or the last row past the end, and shows it.
void tui_list_select(Element list, size_t row);
