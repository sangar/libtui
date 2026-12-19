#include "tui/dialog.h"

#include <assert.h>

#include "tui.h"
#include "tui/element.h"
#include "tui/focus.h"
#include "tui/input.h"

static const double DEFAULT_SHADE = 0.35;

static bool panel_event(Element self, const Event *event, void *state)
{
    const TuiDialogSpec *spec = state;
    Element dialog = element_parent(self);
    if (spec->event != nullptr && spec->event(dialog, event, spec->state)) {
        return true;
    }
    if (event->key == KEY_ESCAPE) {
        tui_dismiss(self.owner);
        return true;
    }
    return false;
}

Element tui_dialog_create(Tui *ui, TuiDialogSpec spec)
{
    TuiDialogSpec *state = arena_push(ui->arena, sizeof *state);
    *state = spec;
    Element dialog = element_create(ui, (ElementSpec){ .position = TUI_ABSOLUTE, .hidden = true,
                                                       .shade = spec.shade > 0 ? spec.shade : DEFAULT_SHADE });
    Element panel = element_create(ui, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_CENTER,
                                                      .align_y = ALIGN_CENTER, .width = spec.width,
                                                      .height = spec.height, .border = BORDER_ROUNDED,
                                                      .padding = 1, .opaque = true, .focusable = true,
                                                      .title = spec.title, .info = spec.info,
                                                      .ops = { .event = panel_event }, .state = state });
    Error added = element_add(dialog, panel, nullptr);
    assert(added == ERR_OK);
    return dialog;
}

Element tui_dialog_panel(Element dialog)
{
    Element panel = element_first_child(dialog);
    const TuiNode *node = node_of(panel);
    return node != nullptr && node->spec.ops.event == panel_event ? panel : (Element){ 0 };
}
