#include "tui/list.h"

#include <limits.h>
#include <stdint.h>

#include "internal.h"
#include "tui/input.h"

enum { GLYPH_SELECTED = 0x258E }; // ▎

typedef struct ListState {
    TuiListSpec spec;
    size_t selected;
    size_t first; // the first row shown, as of the last move
} ListState;

static void list_paint(Canvas *canvas, const void *state);

static ListState *list_of(Element list)
{
    const Node *node = node_of(list);
    return node != nullptr && node->spec.ops.paint == list_paint ? node->spec.state : nullptr;
}

static size_t header_rows(const ListState *list)
{
    return list->spec.paint_header != nullptr ? 1 : 0;
}

// first_shown is the first row to show when rows fit: the one shown last,
// moved only as far as the selection needs, and no further down than the
// rows fill.
static size_t first_shown(const ListState *list, size_t rows)
{
    size_t first = list->first;
    if (list->selected < first) {
        first = list->selected;
    } else if (rows > 0 && list->selected >= first + rows) {
        first = list->selected - rows + 1;
    }
    return min_size(first, list->spec.count > rows ? list->spec.count - rows : 0);
}

// rows_in is how many rows fit in the list as last laid out.
static size_t rows_in(Element list, const ListState *state)
{
    const Node *node = node_of(list);
    int rows = node->frame.height - 2 * node_inset(node) - (int)header_rows(state);
    return rows > 0 ? (size_t)rows : 0;
}

static void move_to(Element list, ListState *state, size_t row)
{
    if (state->spec.count == 0) {
        return;
    }
    state->selected = min_size(row, state->spec.count - 1);
    state->first = first_shown(state, rows_in(list, state));
    element_invalidate(list, WORK_PAINT);
}

static void user_moves(Element list, ListState *state, size_t row)
{
    size_t before = state->selected;
    move_to(list, state, row);
    if (state->selected != before && state->spec.changed != nullptr) {
        state->spec.changed(list, state->selected, state->spec.state);
    }
}

static bool is_char(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && !event->ctrl && !event->alt && event->codepoint == codepoint;
}

static bool is_ctrl(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && event->ctrl && event->codepoint == codepoint;
}

// key_target stores the row key moves the selection to, as list_handle
// would, and reports whether key is one of the list's.
static bool key_target(const Event *event, size_t selected, size_t rows, size_t *row)
{
    size_t page = rows > 1 ? rows - 1 : 1;
    if (event->key == KEY_UP || is_char(event, 'k') || is_ctrl(event, 'p')) {
        *row = selected > 0 ? selected - 1 : 0;
    } else if (event->key == KEY_DOWN || is_char(event, 'j') || is_ctrl(event, 'n')) {
        *row = selected + 1;
    } else if (event->key == KEY_HOME || is_char(event, 'g')) {
        *row = 0;
    } else if (event->key == KEY_END || is_char(event, 'G')) {
        *row = SIZE_MAX;
    } else if (event->key == KEY_PAGE_UP) {
        *row = selected > page ? selected - page : 0;
    } else if (event->key == KEY_PAGE_DOWN) {
        *row = selected + page;
    } else {
        return false;
    }
    return true;
}

static bool activate(Element list, ListState *state)
{
    if (state->spec.count == 0 || state->spec.activate == nullptr) {
        return false;
    }
    state->spec.activate(list, state->selected, state->spec.state);
    return true;
}

static bool pointer_event(Element self, ListState *list, const Event *event)
{
    if (event->mouse == MOUSE_WHEEL_UP || event->mouse == MOUSE_WHEEL_DOWN) {
        bool up = event->mouse == MOUSE_WHEEL_UP;
        user_moves(self, list, up ? (list->selected > 0 ? list->selected - 1 : 0) : list->selected + 1);
        return true;
    }
    if (event->mouse != MOUSE_PRESS) {
        return false;
    }
    size_t rows = rows_in(self, list);
    int y = event->y - node_inset(node_of(self)) - (int)header_rows(list);
    size_t row = first_shown(list, rows) + (size_t)y;
    if (y < 0 || (size_t)y >= rows || row >= list->spec.count) {
        return true;
    }
    if (row == list->selected) {
        activate(self, list);
    } else {
        user_moves(self, list, row);
    }
    return true;
}

static bool list_event(Element self, const Event *event, void *state)
{
    ListState *list = state;
    if (event->key == KEY_MOUSE) {
        return pointer_event(self, list, event);
    }
    if (event->key == KEY_ENTER) {
        return activate(self, list);
    }
    size_t row;
    if (!key_target(event, list->selected, rows_in(self, list), &row)) {
        return false;
    }
    user_moves(self, list, row);
    return true;
}

static TuiSize list_measure(const void *state)
{
    const ListState *list = state;
    size_t rows = header_rows(list) + list->spec.count;
    return (TuiSize){ 0, rows < INT_MAX ? (int)rows : INT_MAX };
}

// paint_selection lays the selection bar under the row on line, fading
// into the background, and the marker in its first column, in the focus
// colour while the list has focus.
static void paint_selection(const Canvas *line, bool focused)
{
    const Tui *ui = line->element.owner;
    if (ui->themed) {
        Rgb background = line->background.set ? line->background.rgb : ui->theme.background;
        for (int x = 0; x < line->area.width; x++) {
            Cell *cell = screen_cell(line->screen, x, 0);
            if (cell != nullptr) {
                double along = (double)x / (double)line->area.width;
                cell->bg = rgb_mix(ui->theme.selection, background, along * along * 0.85);
            }
        }
    }
    Brush marker = tui_brush(ui, focused ? ui->theme.focus : ui->theme.muted);
    screen_glyph(line->screen, 0, 0, GLYPH_SELECTED, marker.fg, marker.attrs);
}

static void list_paint(Canvas *canvas, const void *state)
{
    const ListState *list = state;
    TuiSize size = canvas_size(canvas);
    size_t header = header_rows(list);
    size_t rows = size.height > (int)header ? (size_t)size.height - header : 0;
    size_t first = first_shown(list, rows);
    if (list->spec.paint_header != nullptr) {
        Canvas line = canvas_part(canvas, (Rect){ 0, 0, size.width, 1 });
        canvas_enter(&line);
        list->spec.paint_header(&line, list->spec.state);
    }
    bool focused = element_equal(canvas->element, canvas->element.owner->focus);
    for (size_t i = 0; i < rows && first + i < list->spec.count; i++) {
        size_t row = first + i;
        Canvas line = canvas_part(canvas, (Rect){ 0, (int)(header + i), size.width, 1 });
        canvas_enter(&line);
        if (row == list->selected) {
            paint_selection(&line, focused);
        }
        list->spec.paint_row(&line, row, row == list->selected, list->spec.state);
    }
    draw_thumb(canvas->screen, canvas->element, first, rows, list->spec.count);
    canvas_enter(canvas);
}

Element tui_list_create(Tui *ui, ElementSpec spec, TuiListSpec list)
{
    ListState *state = arena_push(ui->arena, sizeof *state);
    *state = (ListState){ .spec = list };
    spec.focusable = true;
    spec.ops = (ElementOps){ .measure = list_measure, .paint = list_paint, .event = list_event };
    spec.state = state;
    return element_create(ui, spec);
}

void tui_list_set_count(Element list, size_t count)
{
    ListState *state = list_of(list);
    if (state == nullptr || state->spec.count == count) {
        return;
    }
    state->spec.count = count;
    state->selected = count > 0 ? min_size(state->selected, count - 1) : 0;
    state->first = first_shown(state, rows_in(list, state));
    element_invalidate(list, WORK_LAYOUT);
}

size_t tui_list_selected(Element list)
{
    const ListState *state = list_of(list);
    return state != nullptr ? state->selected : 0;
}

void tui_list_select(Element list, size_t row)
{
    ListState *state = list_of(list);
    if (state != nullptr) {
        move_to(list, state, row);
    }
}
