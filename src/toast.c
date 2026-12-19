#include "tui/toast.h"

#include <math.h>
#include <string.h>

#include "canvas.h"
#include "tui.h"
#include "mc/term/ease.h"
#include "tui/draw.h"
#include "tui/element.h"
#include "mc/text/unicode.h"

static const float FADE_IN_MS = 150.0f;
static const float FADE_OUT_MS = 400.0f;

typedef struct ToastState {
    char text[TUI_TOAST_BYTES];
    size_t len;
    int64_t shown_ms;
} ToastState;

static void toast_paint(Canvas *canvas, const void *state);

static ToastState *toast_of(Element toast)
{
    const TuiNode *node = node_of(toast);
    return node != nullptr && node->spec.ops.paint == toast_paint ? node->spec.state : nullptr;
}

static TuiSize toast_measure(const void *state)
{
    const ToastState *toast = state;
    return toast->len > 0 ? (TuiSize){ (int)unicode_width((String){ toast->text, toast->len }) + 4, 3 } : (TuiSize){ 0 };
}

// toast_paint draws the note while it shows, its colours rising from the
// background as it fades in and sinking back as it fades out.
static void toast_paint(Canvas *canvas, const void *state)
{
    const ToastState *toast = state;
    const Tui *ui = canvas->element.owner;
    float age = (float)(ui->now_ms - toast->shown_ms);
    if (toast->len == 0 || age < 0 || age >= (float)TUI_TOAST_MS) {
        return;
    }
    canvas_animate(canvas);
    TuiSize size = canvas_size(canvas);
    Rect rect = { 0, 0, size.width, size.height };
    Screen *screen = canvas->screen;
    String text = { toast->text, toast->len };
    if (!ui->themed) {
        screen_paint_default(screen, rect, TUI_PAPER);
        draw_panel(screen, rect, (Panel){ .border = TUI_INK, .glow = TUI_INK, .attrs = ATTR_DEFAULT_FG });
        screen_text(screen, 2, 1, size.width - 4, text, TUI_INK, ATTR_DEFAULT_FG);
        return;
    }
    const TuiTheme *theme = &ui->theme;
    float shown = fminf(fminf(age / FADE_IN_MS, ((float)TUI_TOAST_MS - age) / FADE_OUT_MS), 1.0f);
    double alpha = ease_out_cubic(shown);
    Rgb under = canvas->background.set ? canvas->background.rgb : theme->background;
    Rgb background = rgb_mix(under, theme->surface, alpha);
    Rgb border = rgb_mix(under, theme->focus, alpha);
    screen_paint(screen, rect, background);
    draw_panel(screen, rect, (Panel){ .border = rgb_mix(background, border, 0.6), .glow = border });
    screen_text(screen, 2, 1, size.width - 4, text, rgb_mix(under, theme->text, alpha), 0);
}

Element tui_toast_create(Tui *ui)
{
    ToastState *state = arena_push(ui->arena, sizeof *state);
    return element_create(ui, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_END, .align_y = ALIGN_END, .x = -1,
                                             .width = tui_fit(), .height = tui_fit(), .pass_through = true,
                                             .z = 1, .ops = { .measure = toast_measure, .paint = toast_paint },
                                             .state = state });
}

void tui_toast_show(Element toast, String text)
{
    ToastState *state = toast_of(toast);
    if (state == nullptr) {
        return;
    }
    size_t len = min_size(text.len, sizeof state->text);
    while (len < text.len && len > 0 && ((unsigned char)text.data[len] & 0xc0) == 0x80) {
        len--;
    }
    memcpy(state->text, text.data, len);
    state->len = len;
    state->shown_ms = toast.owner->now_ms;
    element_invalidate(toast, WORK_LAYOUT);
}
