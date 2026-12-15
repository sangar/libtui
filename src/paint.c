#include "tui/tui.h"

#include "internal.h"
#include "mc/container/sort.h"

// BORDER_GLYPHS are each kind's horizontal, vertical, top-left, top-right,
// bottom-left and bottom-right glyphs.
static const uint32_t BORDER_GLYPHS[][6] = {
    [BORDER_NONE] = { 0 },
    [BORDER_NORMAL] = { U'─', U'│', U'┌', U'┐', U'└', U'┘' },
    [BORDER_ROUNDED] = { U'─', U'│', U'╭', U'╮', U'╰', U'╯' },
    [BORDER_THICK] = { U'━', U'┃', U'┏', U'┓', U'┗', U'┛' },
    [BORDER_DOUBLE] = { U'═', U'║', U'╔', U'╗', U'╚', U'╝' },
    [BORDER_HIDDEN] = { ' ', ' ', ' ', ' ', ' ', ' ' },
};

static int compare_z(const void *context, const void *a, const void *b)
{
    int za = node_of(*(const Element *)a)->spec.z;
    int zb = node_of(*(const Element *)b)->spec.z;
    return (za > zb) - (za < zb);
}

// collect appends element and its subtree to the paint order: a parent before
// its children, and its children by ascending z, each subtree whole before
// the next sibling's. Equal z keeps insertion order, so the later is on top.
static void collect(Tui *ui, Arena *scratch, Element element)
{
    const Node *node = node_of(element);
    if (node->spec.hidden || rect_is_empty(node->clip)) {
        return;
    }
    ui->order = arena_grow(ui->arena, ui->order, &ui->order_capacity, ui->order_count, sizeof *ui->order);
    ui->order[ui->order_count++] = element;

    ArenaMark mark = arena_mark(scratch);
    size_t count = 0;
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        count++;
    }
    Element *children = arena_push(scratch, arena_size_mul(count, sizeof *children));
    count = 0;
    for (Element child = node->first_child; element_is_live(child); child = node_of(child)->next_sibling) {
        children[count++] = child;
    }
    sort_stable(scratch, children, count, sizeof *children, compare_z, nullptr);
    for (size_t i = 0; i < count; i++) {
        collect(ui, scratch, children[i]);
    }
    arena_release(mark);
}

void tui_refresh(Tui *ui, Arena *scratch)
{
    if (ui->pending >= WORK_LAYOUT) {
        layout_update(ui, scratch, ui->size);
    }
    if (ui->pending >= WORK_ORDER) {
        layout_project(ui);
        ui->order_count = 0;
        collect(ui, scratch, ui->root);
        ui->pending = WORK_PAINT;
    }
}

static void put_clipped(Screen *screen, Rect clip, int x, int y, uint32_t glyph)
{
    if (rect_contains(clip, x, y)) {
        screen_glyph(screen, x, y, glyph, TUI_INK, ATTR_DEFAULT_FG);
    }
}

// draw_border draws each edge of bounds where it lies inside clip, so a
// clipped element shows no border at the clip's edge.
static void draw_border(Screen *screen, Rect bounds, Rect clip, BorderKind kind)
{
    if (bounds.width < 2 || bounds.height < 2) {
        return;
    }
    const uint32_t *glyphs = BORDER_GLYPHS[kind];
    int right = bounds.x + bounds.width - 1;
    int bottom = bounds.y + bounds.height - 1;
    for (int x = bounds.x + 1; x < right; x++) {
        put_clipped(screen, clip, x, bounds.y, glyphs[0]);
        put_clipped(screen, clip, x, bottom, glyphs[0]);
    }
    for (int y = bounds.y + 1; y < bottom; y++) {
        put_clipped(screen, clip, bounds.x, y, glyphs[1]);
        put_clipped(screen, clip, right, y, glyphs[1]);
    }
    put_clipped(screen, clip, bounds.x, bounds.y, glyphs[2]);
    put_clipped(screen, clip, right, bounds.y, glyphs[3]);
    put_clipped(screen, clip, bounds.x, bottom, glyphs[4]);
    put_clipped(screen, clip, right, bottom, glyphs[5]);
}

// backdrop fades what is painted in rect toward tint, or dims it without colours.
static void backdrop(const Tui *ui, Screen *screen, Rect rect, const ElementSpec *spec)
{
    if (ui->depth != COLOR_DEPTH_NONE) {
        screen_fade(screen, rect, spec->tint, spec->fade);
        return;
    }
    for (int y = rect.y; y < rect.y + rect.height; y++) {
        for (int x = rect.x; x < rect.x + rect.width; x++) {
            Cell *cell = screen_cell(screen, x, y);
            cell->attrs = (uint8_t)(cell->attrs | ATTR_DIM);
        }
    }
}

static void paint_element(const Tui *ui, Arena *scratch, Screen *screen, Element element)
{
    const Node *node = node_of(element);
    const ElementSpec *spec = &node->spec;
    if (spec->fade > 0) {
        backdrop(ui, screen, node->clip, spec);
    }
    if (spec->opaque) {
        fill_blank(screen, node->clip);
    }
    if (spec->border != BORDER_NONE) {
        draw_border(screen, node->bounds, node->clip, element_equal(element, ui->focus) ? BORDER_THICK : spec->border);
    }
    Rect clip = rect_intersect(node->clip, node->viewport);
    if (rect_is_empty(clip)) {
        return;
    }
    Rect viewport = node->viewport;
    screen_view(screen, viewport.x, viewport.y, viewport.width, viewport.height, clip);
    Canvas canvas = { .screen = screen, .scratch = scratch, .size = { viewport.width, viewport.height } };
    if (spec->text.len > 0) {
        canvas_text(&canvas, 0, 0, spec->text, 0);
    }
    if (spec->ops.paint != nullptr) {
        spec->ops.paint(&canvas, spec->state);
    }
    screen_view_reset(screen);
}

bool tui_frame(Tui *ui, Arena *scratch, Screen *screen)
{
    TuiSize size = { screen_width(screen), screen_height(screen) };
    if (size.width != ui->size.width || size.height != ui->size.height) {
        ui->size = size;
        tui_mark(ui, WORK_LAYOUT);
    }
    focus_repair(ui);
    tui_refresh(ui, scratch);
    if (ui->pending == WORK_NONE) {
        return false;
    }
    fill_blank(screen, (Rect){ 0, 0, size.width, size.height });
    for (size_t i = 0; i < ui->order_count; i++) {
        paint_element(ui, scratch, screen, ui->order[i]);
    }
    ui->pending = WORK_NONE;
    return true;
}
