#include "tui/paint.h"

#include "canvas.h"
#include "element.h"
#include "focus.h"
#include "layout.h"
#include "paint.h"
#include "screen.h"
#include "tui.h"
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
    const TuiNode *node = node_of(element);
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

enum {
    GLYPH_THUMB = 0x2503,       // ┃
    GLYPH_HEAVY_THUMB = 0x2588, // █, which shows on a heavy border
};

// border_is_heavy reports whether element's border shows heavy: as its kind,
// or for focus that no colour shows.
static bool border_is_heavy(const Tui *ui, Element element)
{
    bool focused = element_equal(element, ui->focus);
    return node_of(element)->spec.border == BORDER_THICK ||
           (focused && (!ui->themed || ui->depth == COLOR_DEPTH_NONE));
}

// draw_thumb sizes the thumb to the share of items that shows, as bprocs
// does, and leaves the track bare when everything shows.
void draw_thumb(Screen *screen, Element element, size_t first, size_t visible, size_t total)
{
    const Tui *ui = element.owner;
    const TuiNode *node = node_of(element);
    Rect bounds = node->bounds;
    int track = bounds.height - 2;
    if (node->spec.border == BORDER_NONE || total <= visible || track < 2) {
        return;
    }
    int thumb = (int)((size_t)track * visible / total);
    thumb = thumb < 1 ? 1 : thumb;
    int start = (int)((size_t)(track - thumb) * min_size(first, total - visible) / (total - visible));
    uint32_t glyph = border_is_heavy(ui, element) ? GLYPH_HEAVY_THUMB : GLYPH_THUMB;
    Brush brush = tui_brush(ui, ui->theme.focus);
    screen_view(screen, 0, 0, ui->size.width, ui->size.height, node->clip);
    for (int i = 0; i < thumb; i++) {
        screen_glyph(screen, bounds.x + bounds.width - 1, bounds.y + 1 + start + i, glyph, brush.fg, brush.attrs);
    }
    screen_view_reset(screen);
}

// border_panel is how an element's border looks: in the theme, lit toward
// its focus colour and brighter with focus, or without a theme in the
// terminal's own colours. Focus that no colour shows is a heavy border.
static Panel border_panel(const Tui *ui, Element element)
{
    const ElementSpec *spec = &node_of(element)->spec;
    bool focused = element_equal(element, ui->focus);
    Panel panel = { .title = spec->title, .info = spec->info,
                    .glyphs = BORDER_GLYPHS[border_is_heavy(ui, element) ? BORDER_THICK : spec->border] };
    if (!ui->themed) {
        panel.title_color = panel.info_color = panel.border = panel.glow = TUI_INK;
        panel.attrs = ATTR_DEFAULT_FG;
        return panel;
    }
    const TuiTheme *theme = &ui->theme;
    Rgb border = spec->border_color.set ? spec->border_color.rgb : theme->border;
    panel.title_color = spec->title_color.set ? spec->title_color.rgb : theme->text;
    panel.info_color = spec->info_color.set ? spec->info_color.rgb : theme->muted;
    panel.border = focused ? rgb_mix(theme->focus, border, 0.55) : border;
    panel.glow = focused ? theme->focus : rgb_mix(border, theme->focus, 0.4);
    return panel;
}

// draw_border draws the border where it lies inside the element's clip, so a
// clipped element shows no border at the clip's edge.
static void draw_border(Screen *screen, Element element)
{
    const Tui *ui = element.owner;
    const TuiNode *node = node_of(element);
    screen_view(screen, 0, 0, ui->size.width, ui->size.height, node->clip);
    draw_panel(screen, node->bounds, border_panel(ui, element));
    screen_view_reset(screen);
}

// own_background is what opaque element fills with: its own background, or
// the theme's surface inside the presented modal and its background elsewhere.
static TuiColor own_background(const Tui *ui, Element element)
{
    const ElementSpec *spec = &node_of(element)->spec;
    if (spec->background.set || !ui->themed || !element_is_live(ui->scope) || !element_within(element, ui->scope)) {
        return spec->background;
    }
    return tui_rgb(ui->theme.surface);
}

// background_under is the background element paints over: that of the
// nearest opaque element from it up, or the theme's.
static TuiColor background_under(const Tui *ui, Element element)
{
    for (Element at = element; element_is_live(at); at = node_of(at)->parent) {
        if (node_of(at)->spec.opaque) {
            return own_background(ui, at);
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
    const TuiNode *node = node_of(element);
    const ElementSpec *spec = &node->spec;
    if (spec->shade > 0 || spec->fade > 0) {
        backdrop(ui, screen, node->clip, spec);
    }
    if (spec->opaque) {
        fill_blank(ui, screen, node->clip, own_background(ui, element));
    }
    if (spec->border != BORDER_NONE) {
        draw_border(screen, element);
        if (spec->scroller) {
            draw_thumb(screen, element, (size_t)node->scroll, (size_t)node->viewport.height,
                       (size_t)node->content_height);
        }
    }
    Rect clip = rect_intersect(node->clip, node->viewport);
    if (rect_is_empty(clip)) {
        return;
    }
    Canvas canvas = { .screen = screen, .scratch = scratch, .element = element, .area = node->viewport,
                      .clip = clip, .background = background_under(ui, element) };
    canvas_enter(&canvas);
    if (spec->text.len > 0) {
        Brush brush = tui_brush(ui, ui->theme.text);
        canvas_text(&canvas, 0, 0, spec->text, brush.fg, brush.attrs);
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
    ui->next_frame_ms = INT64_MAX;
    fill_blank(ui, screen, (Rect){ 0, 0, size.width, size.height }, (TuiColor){ 0 });
    for (size_t i = 0; i < ui->order_count; i++) {
        paint_element(ui, scratch, screen, ui->order[i]);
    }
    ui->pending = WORK_NONE;
    return true;
}
