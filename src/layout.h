#pragma once

#include "mc/core/arena.h"
#include "tui.h"

// What the rest of libtui needs from layout.c beyond tui/layout.h.

int node_inset(const TuiNode *node);

// layout_update measures and arranges the tree for size.
void layout_update(Tui *ui, Arena *scratch, TuiSize size);
// layout_project computes bounds, clip and viewport, and clamps scrolling.
void layout_project(Tui *ui);
