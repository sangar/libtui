#include "tui/field.h"

#include <string.h>

#include "internal.h"
#include "mc/text/utf8.h"
#include "tui/input.h"

enum { GLYPH_CURSOR = 0x2588 }; // █

typedef struct FieldState {
    TuiFieldSpec spec;
    char *text;
    size_t len;
} FieldState;

static void field_paint(Canvas *canvas, const void *state);

static FieldState *field_of(Element field)
{
    const Node *node = node_of(field);
    return node != nullptr && node->spec.ops.paint == field_paint ? node->spec.state : nullptr;
}

static String text_of(const FieldState *field)
{
    return (String){ field->text, field->len };
}

static bool is_control(uint32_t codepoint)
{
    return codepoint < 0x20 || (codepoint >= 0x7f && codepoint < 0xa0);
}

// append adds the characters of text that are not controls while they fit.
static void append(FieldState *field, String text)
{
    size_t position = 0;
    while (position < text.len) {
        size_t start = position;
        uint32_t codepoint;
        utf8_decode(text, &position, &codepoint);
        size_t bytes = position - start;
        if (is_control(codepoint)) {
            continue;
        }
        if (field->len + bytes > field->spec.capacity) {
            return;
        }
        memcpy(field->text + field->len, text.data + start, bytes);
        field->len += bytes;
    }
}

static void back_one(FieldState *field)
{
    while (field->len > 0 && ((unsigned char)field->text[--field->len] & 0xc0) == 0x80) {
    }
}

static bool field_event(Element self, const Event *event, void *state)
{
    FieldState *field = state;
    size_t before = field->len;
    if (event->key == KEY_CHAR && !event->ctrl && !event->alt) {
        char bytes[UTF8_MAX_BYTES];
        append(field, (String){ bytes, utf8_encode(event->codepoint, bytes) });
    } else if (event->key == KEY_PASTE) {
        append(field, input_paste_text(event->raw));
    } else if (event->key == KEY_BACKSPACE) {
        back_one(field);
    } else {
        return false;
    }
    if (field->len != before) {
        element_invalidate(self, WORK_LAYOUT);
        if (field->spec.changed != nullptr) {
            field->spec.changed(self, text_of(field), field->spec.state);
        }
    }
    return true;
}

static TuiSize field_measure(const void *state)
{
    return (TuiSize){ (int)utf8_width(text_of(state)) + 1, 1 };
}

// shown_tail is the end of text that fits in width with the cursor after it.
static String shown_tail(String text, int width)
{
    int columns = (int)utf8_width(text);
    size_t position = 0;
    while (columns + 1 > width && position < text.len) {
        uint32_t codepoint;
        utf8_decode(text, &position, &codepoint);
        columns -= utf8_codepoint_width(codepoint);
    }
    return str_slice(text, position, text.len);
}

// field_paint draws the text, and with focus a cursor cell after it: in the
// text colour, or a block where no colour shows.
static void field_paint(Canvas *canvas, const void *state)
{
    const FieldState *field = state;
    const Tui *ui = canvas->element.owner;
    Brush brush = tui_brush(ui, ui->theme.text);
    int x = canvas_text(canvas, 0, 0, shown_tail(text_of(field), canvas_size(canvas).width), brush.fg, brush.attrs);
    if (!element_equal(canvas->element, ui->focus)) {
        return;
    }
    if (!ui->themed || ui->depth == COLOR_DEPTH_NONE) {
        canvas_glyph(canvas, x, 0, GLYPH_CURSOR, brush.fg, brush.attrs);
        return;
    }
    Cell *cursor = screen_cell(canvas->screen, x, 0);
    if (cursor != nullptr) {
        cursor->bg = ui->theme.text;
    }
}

Element tui_field_create(Tui *ui, ElementSpec spec, TuiFieldSpec field)
{
    FieldState *state = arena_push(ui->arena, sizeof *state);
    *state = (FieldState){ .spec = field, .text = arena_push(ui->arena, field.capacity) };
    spec.focusable = true;
    spec.ops = (ElementOps){ .measure = field_measure, .paint = field_paint, .event = field_event };
    spec.state = state;
    return element_create(ui, spec);
}

String tui_field_text(Element field)
{
    const FieldState *state = field_of(field);
    return state != nullptr ? text_of(state) : (String){ 0 };
}

void tui_field_set_text(Element field, String text)
{
    FieldState *state = field_of(field);
    if (state != nullptr) {
        state->len = 0;
        append(state, text);
        element_invalidate(field, WORK_LAYOUT);
    }
}
