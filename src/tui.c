#include "tui/tui.h"

#include "tui.h"

Length tui_cells(int cells)
{
    return (Length){ .kind = LENGTH_CELLS, .cells = cells > 0 ? cells : 0 };
}

Length tui_fit(void)
{
    return (Length){ .kind = LENGTH_FIT };
}

Length tui_fill(void)
{
    return (Length){ .kind = LENGTH_FILL };
}

TuiColor tui_rgb(Rgb rgb)
{
    return (TuiColor){ true, rgb };
}

Tui *tui_create(Arena *arena, ColorDepth depth)
{
    Tui *ui = arena_push(arena, sizeof *ui);
    ui->arena = arena;
    ui->nodes = pool_create(arena, sizeof(TuiNode));
    ui->depth = depth;
    // The root is a zero node: a transparent column that fills the screen.
    ui->root = (Element){ ui, pool_alloc(ui->nodes) };
    ui->pending = WORK_LAYOUT;
    ui->next_frame_ms = INT64_MAX;
    return ui;
}

void tui_set_depth(Tui *ui, ColorDepth depth)
{
    if (ui->depth != depth) {
        ui->depth = depth;
        tui_mark(ui, WORK_PAINT);
    }
}

void tui_set_theme(Tui *ui, const TuiTheme *theme)
{
    ui->themed = theme != nullptr;
    if (theme != nullptr) {
        ui->theme = *theme;
    }
    tui_mark(ui, WORK_PAINT);
}

void tui_set_time(Tui *ui, int64_t now_ms)
{
    ui->now_ms = now_ms;
    if (now_ms >= ui->next_frame_ms) {
        tui_mark(ui, WORK_PAINT);
    }
}

int64_t tui_now_ms(const Tui *ui)
{
    return ui->now_ms;
}

bool tui_animating(const Tui *ui)
{
    return ui->next_frame_ms != INT64_MAX;
}

int64_t tui_next_frame_ms(const Tui *ui)
{
    return ui->next_frame_ms;
}

Element tui_root(const Tui *ui)
{
    return ui->root;
}

TuiNode *node_of(Element element)
{
    return element.owner != nullptr ? pool_get(element.owner->nodes, element.slot) : nullptr;
}

void tui_mark(Tui *ui, Work work)
{
    ui->pending = work > ui->pending ? work : ui->pending;
}

Element tui_scope(const Tui *ui)
{
    return node_of(ui->scope) != nullptr ? ui->scope : ui->root;
}
