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
// moved only as far as the selection and its margin need, and no further
// down than the rows fill.
static size_t first_shown(const ListState *list, size_t rows)
{
    size_t first = list->first;
    size_t margin = rows > 0 ? min_size(list->spec.margin, (rows - 1) / 2) : 0;
    if (list->selected < first + margin) {
        first = list->selected > margin ? list->selected - margin : 0;
    } else if (rows > 0 && list->selected + margin >= first + rows) {
        first = list->selected + margin + 1 - rows;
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

// key_move is what key does, as it would to list_handle.
static TuiListMove key_move(const Event *event)
{
    if (event->key == KEY_UP || key_is_char(event, 'k') || key_is_ctrl(event, 'p')) {
        return TUI_LIST_UP;
    }
    if (event->key == KEY_DOWN || key_is_char(event, 'j') || key_is_ctrl(event, 'n')) {
        return TUI_LIST_DOWN;
    }
    if (event->key == KEY_HOME || key_is_char(event, 'g')) {
        return TUI_LIST_FIRST;
    }
    if (event->key == KEY_END || key_is_char(event, 'G')) {
        return TUI_LIST_LAST;
    }
    return event->key == KEY_PAGE_UP     ? TUI_LIST_PAGE_UP
           : event->key == KEY_PAGE_DOWN ? TUI_LIST_PAGE_DOWN
           : event->key == KEY_ENTER     ? TUI_LIST_ACTIVATE
                                         : TUI_LIST_NOTHING;
}

// target is the row move takes the selection to when rows show; past the end is the last.
static size_t target(const ListState *list, TuiListMove move, size_t rows)
{
    size_t selected = list->selected;
    size_t page = list->spec.whole_pages ? rows : rows > 1 ? rows - 1 : 0;
    page = page > 0 ? page : 1;
    bool wraps = list->spec.wrap && list->spec.count > 0;
    switch (move) {
    case TUI_LIST_UP:
        return selected > 0 ? selected - 1 : wraps ? list->spec.count - 1 : 0;
    case TUI_LIST_DOWN:
        return wraps && selected + 1 == list->spec.count ? 0 : selected + 1;
    case TUI_LIST_PAGE_UP:
        return selected > page ? selected - page : 0;
    case TUI_LIST_PAGE_DOWN:
        return selected + page;
    case TUI_LIST_FIRST:
        return 0;
    case TUI_LIST_LAST:
        return SIZE_MAX;
    case TUI_LIST_NOTHING:
    case TUI_LIST_ACTIVATE:
        break;
    }
    return selected;
}

static bool activate(Element list, ListState *state)
{
    if (state->spec.count == 0 || state->spec.activate == nullptr) {
        return false;
    }
    state->spec.activate(list, state->selected, state->spec.state);
    return true;
}

static bool apply(Element self, ListState *list, TuiListMove move)
{
    if (move == TUI_LIST_NOTHING || move == TUI_LIST_ACTIVATE) {
        return move == TUI_LIST_ACTIVATE && activate(self, list);
    }
    user_moves(self, list, target(list, move, rows_in(self, list)));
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
    return apply(self, list, list->spec.keys != nullptr ? list->spec.keys(event, list->spec.state) : key_move(event));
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
        if (row == list->selected && !list->spec.plain) {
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

bool tui_list_move(Element list, TuiListMove move)
{
    ListState *state = list_of(list);
    return state != nullptr && apply(list, state, move);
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

size_t tui_list_first(Element list)
{
    const ListState *state = list_of(list);
    return state != nullptr ? first_shown(state, rows_in(list, state)) : 0;
}

void tui_list_select(Element list, size_t row)
{
    ListState *state = list_of(list);
    if (state != nullptr) {
        move_to(list, state, row);
    }
}
