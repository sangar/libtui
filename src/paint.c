#include "tui/tui.h"

#include "internal.h"
#include "tui/draw.h"
#include "mc/container/sort.h"

// BORDER_GLYPHS are each kind's frame; the zero BoxGlyphs are rounded.
static const BoxGlyphs BORDER_GLYPHS[] = {
    [BORDER_NORMAL] = { U'─', U'│', U'┌', U'┐', U'└', U'┘', U'┤', U'├' },
    [BORDER_ROUNDED] = { 0 },
    [BORDER_THICK] = { U'━', U'┃', U'┏', U'┓', U'┗', U'┛', U'┫', U'┣' },
    [BORDER_DOUBLE] = { U'═', U'║', U'╔', U'╗', U'╚', U'╝', U'╡', U'╞' },
    [BORDER_HIDDEN] = { ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' },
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

// border_panel is how an element's border looks: in the theme, lit toward
// its focus colour and brighter with focus, or without a theme in the
// terminal's own colours. Focus that no colour shows is a heavy border.
static Panel border_panel(const Tui *ui, const ElementSpec *spec, bool focused)
{
    bool heavy = focused && (!ui->themed || ui->depth == COLOR_DEPTH_NONE);
    Panel panel = { .title = spec->title, .info = spec->info,
                    .glyphs = BORDER_GLYPHS[heavy ? BORDER_THICK : spec->border] };
    if (!ui->themed) {
        panel.title_color = panel.info_color = panel.border = panel.glow = TUI_INK;
        panel.attrs = ATTR_DEFAULT_FG;
        return panel;
    }
    const TuiTheme *theme = &ui->theme;
    Rgb border = spec->border_color.set ? spec->border_color.rgb : theme->border;
    panel.title_color = theme->text;
    panel.info_color = theme->muted;
    panel.border = focused ? rgb_mix(theme->focus, border, 0.55) : border;
    panel.glow = focused ? theme->focus : rgb_mix(border, theme->focus, 0.4);
    return panel;
}

// draw_border draws the border where it lies inside the element's clip, so a
// clipped element shows no border at the clip's edge.
static void draw_border(const Tui *ui, Screen *screen, const Node *node, bool focused)
{
    screen_view(screen, 0, 0, ui->size.width, ui->size.height, node->clip);
    draw_panel(screen, node->bounds, border_panel(ui, &node->spec, focused));
    screen_view_reset(screen);
}

// background_under is the background element paints over: that of the
// nearest opaque element from it up, or the theme's.
static TuiColor background_under(Element element)
{
    for (Element at = element; element_is_live(at); at = node_of(at)->parent) {
        const ElementSpec *spec = &node_of(at)->spec;
        if (spec->opaque) {
            return spec->background;
        }
    }
    return (TuiColor){ 0 };
}

// backdrop shades and fades what is painted in rect, or dims it without colours.
static void backdrop(const Tui *ui, Screen *screen, Rect rect, const ElementSpec *spec)
{
    if (ui->depth != COLOR_DEPTH_NONE) {
        if (spec->shade > 0) {
            screen_shade(screen, rect, spec->shade);
        }
        if (spec->fade > 0) {
            screen_fade(screen, rect, spec->tint, spec->fade);
        }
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
    if (spec->shade > 0 || spec->fade > 0) {
        backdrop(ui, screen, node->clip, spec);
    }
    if (spec->opaque) {
        fill_blank(ui, screen, node->clip, spec->background);
    }
    if (spec->border != BORDER_NONE) {
        draw_border(ui, screen, node, element_equal(element, ui->focus));
    }
    Rect clip = rect_intersect(node->clip, node->viewport);
    if (rect_is_empty(clip)) {
        return;
    }
    Rect viewport = node->viewport;
    screen_view(screen, viewport.x, viewport.y, viewport.width, viewport.height, clip);
    Canvas canvas = { .screen = screen, .scratch = scratch, .size = { viewport.width, viewport.height }, .ui = ui,
                      .background = background_under(element) };
    if (spec->text.len > 0) {
        canvas_text(&canvas, 0, 0, spec->text, ui->themed ? ui->theme.text : TUI_INK,
                    ui->themed ? 0 : ATTR_DEFAULT_FG);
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
    fill_blank(ui, screen, (Rect){ 0, 0, size.width, size.height }, (TuiColor){ 0 });
    for (size_t i = 0; i < ui->order_count; i++) {
        paint_element(ui, scratch, screen, ui->order[i]);
    }
    ui->pending = WORK_NONE;
    return true;
}
