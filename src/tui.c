#include "tui/tui.h"

#include "internal.h"

Tui *tui_create(Arena *arena, ColorDepth depth)
{
    Tui *ui = arena_push(arena, sizeof *ui);
    ui->arena = arena;
    ui->nodes = pool_create(arena, sizeof(Node));
    ui->depth = depth;
    ui->root = element_create(ui, (ElementSpec){ 0 });
    ui->pending = WORK_LAYOUT;
    return ui;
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
    if (ui->animating) {
        tui_mark(ui, WORK_PAINT);
    }
}

bool tui_animating(const Tui *ui)
{
    return ui->animating;
}

Element tui_root(const Tui *ui)
{
    return ui->root;
}

Node *node_of(Element element)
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
