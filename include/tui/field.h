#pragma once

#include "tui/layout.h"
#include "tui/tui.h"

// TuiFieldSpec describes a text field: the bytes it holds at most, and
// changed, which hears its text after each edit; state is borrowed and
// passed to it.
typedef struct TuiFieldSpec {
    size_t capacity;
    void (*changed)(Element field, String text, void *state);
    void *state;
} TuiFieldSpec;

// tui_field_create makes a focusable line of editable text laid out as spec
// says. Typed characters and pastes go on its end, without controls, while
// they fit, and Backspace takes back the last character; other keys, such as
// Enter and Escape, go on to its ancestors. While it has focus a cursor cell
// follows the text, whose end shows when it is wider than the field.
Element tui_field_create(Tui *ui, ElementSpec spec, TuiFieldSpec field);
// tui_field_text is the field's text, valid until it changes.
String tui_field_text(Element field);
// tui_field_set_text replaces the text with as much of text as fits, without
// telling changed.
void tui_field_set_text(Element field, String text);
