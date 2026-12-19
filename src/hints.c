#include "tui/hints.h"

#include "canvas.h"
#include "tui.h"
#include "mc/text/unicode.h"
#include "tui/element.h"

enum { HINT_GAP = 2 };

typedef struct HintsState {
    const TuiHint *hints;
    size_t count;
} HintsState;

static void hints_paint(Canvas *canvas, const void *state);

static HintsState *hints_of(Element element)
{
    const TuiNode *node = node_of(element);
    return node != nullptr && node->spec.ops.paint == hints_paint ? node->spec.state : nullptr;
}

static int hint_width(TuiHint hint)
{
    return (int)unicode_width(hint.key) + 1 + (int)unicode_width(hint.label);
}

static TuiSize hints_measure(const void *state)
{
    const HintsState *hints = state;
    int width = 0;
    for (size_t i = 0; i < hints->count; i++) {
        width += (i > 0 ? HINT_GAP : 0) + hint_width(hints->hints[i]);
    }
    return (TuiSize){ width, 1 };
}

static void hints_paint(Canvas *canvas, const void *state)
{
    const HintsState *hints = state;
    const Tui *ui = canvas->element.owner;
    Brush key = tui_brush(ui, ui->theme.highlight);
    Brush label = tui_brush(ui, ui->theme.muted);
    int x = 0;
    for (size_t i = 0; i < hints->count; i++) {
        TuiHint hint = hints->hints[i];
        if (x + hint_width(hint) > canvas_size(canvas).width) {
            return;
        }
        x += canvas_text(canvas, x, 0, hint.key, key.fg, (uint8_t)(key.attrs | ATTR_BOLD)) + 1;
        x += canvas_text(canvas, x, 0, hint.label, label.fg, label.attrs) + HINT_GAP;
    }
}

Element tui_hints_create(Tui *ui, ElementSpec spec, const TuiHint *hints, size_t count)
{
    HintsState *state = arena_push(ui->arena, sizeof *state);
    *state = (HintsState){ hints, count };
    spec.ops = (ElementOps){ .measure = hints_measure, .paint = hints_paint };
    spec.state = state;
    return element_create(ui, spec);
}

void tui_hints_set(Element element, const TuiHint *hints, size_t count)
{
    HintsState *state = hints_of(element);
    if (state != nullptr) {
        *state = (HintsState){ hints, count };
        element_invalidate(element, WORK_LAYOUT);
    }
}
