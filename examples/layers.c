// layers is libtui's acceptance demo: a list of readings beside two
// overlapping cards, a meter that moves between them and a modal help.
//
//     layers                           run in the terminal
//     layers --snapshot WxH [event…]   print the screen after the events
//     layers --fail-after FRAMES       fail after writing FRAMES frames
//
// It uses libtui's public API and libmc only. The host loop owns the
// terminal, so libtui could equally run inside another program's loop.

#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mc/core/arena.h"
#include "mc/platform/platform.h"
#include "mc/platform/terminal.h"
#include "mc/term/input.h"
#include "mc/term/screen.h"
#include "mc/term/style.h"
#include "mc/text/str.h"
#include "mc/text/utf8.h"
#include "tui/canvas.h"
#include "tui/element.h"
#include "tui/input.h"
#include "tui/layout.h"
#include "tui/tui.h"

enum { SAMPLE_COUNT = 40, LABEL_BYTES = 40, MIN_WIDTH = 60, MIN_HEIGHT = 15, INPUT_BYTES = 4096, ESCAPE_WAIT_MS = 50 };

// The terminal modes the demo turns on: the alternate screen, a hidden
// cursor and mouse reports in SGR form. MODES_OFF turns them off again.
static const char MODES_ON[] = "\x1b[?1049h\x1b[?25l\x1b[?1000h\x1b[?1006h";
static const char MODES_OFF[] = "\x1b[?1006l\x1b[?1000l\x1b[?25h\x1b[?1049l";

static const char USAGE[] = "usage: layers [--snapshot WxH [event...] | --fail-after FRAMES]\n"
                            "events: key:<k> with k one character or up, down, tab, backtab, enter, esc;\n"
                            "        click:<x>,<y> from zero; resize:<w>x<h>\n";

static const char *const HELP_LINES[] = {
    "↑ ↓ or j k     move the selection",
    "Tab Shift-Tab  move focus",
    "z              raise card A above B",
    "m              move the meter",
    "Enter or Esc   close this help",
    "q or Ctrl-C    quit, Ctrl-Z suspend",
};

// Readings is the meter's state: the selected reading and the highest seen.
typedef struct {
    int value;
    int peak;
} Readings;

typedef struct {
    Arena *scratch;
    Tui *ui;
    Readings readings;
    int selected;
    // label_text holds each sample's label, unselected and selected; the labels borrow it.
    char label_text[SAMPLE_COUNT][2][LABEL_BYTES];
    Element labels[SAMPLE_COUNT];
    Element samples;
    Element card_a;
    Element card_b;
    Element meter;
    Element help;
} Demo;

typedef enum { ACTION_NONE, ACTION_QUIT, ACTION_SUSPEND } Action;

static int reading_of(int sample)
{
    return (sample * 37 + 11) % 100;
}

// ---- the meter, a custom element ----

static TuiSize meter_measure(const void *state)
{
    return (TuiSize){ 20, 3 };
}

static void meter_paint(Canvas *canvas, const void *state)
{
    const Readings *readings = state;
    TuiSize size = canvas_size(canvas);
    char line[32];
    snprintf(line, sizeof line, "reading %3d", readings->value);
    canvas_text(canvas, 0, 0, S(line), ATTR_BOLD);
    int filled = size.width * readings->value / 100;
    for (int x = 0; x < size.width; x++) {
        canvas_glyph(canvas, x, 1, x < filled ? U'■' : U'·', 0);
    }
    snprintf(line, sizeof line, "peak    %3d", readings->peak);
    canvas_text(canvas, 0, 2, S(line), 0);
}

// ---- behaviour ----

static void select_sample(Demo *demo, int sample)
{
    if (sample < 0 || sample >= SAMPLE_COUNT || sample == demo->selected) {
        return;
    }
    Error unselected = element_set_text(demo->labels[demo->selected], S(demo->label_text[demo->selected][0]), nullptr);
    Error selected = element_set_text(demo->labels[sample], S(demo->label_text[sample][1]), nullptr);
    assert(unselected == ERR_OK && selected == ERR_OK);
    demo->selected = sample;
    demo->readings.value = reading_of(sample);
    demo->readings.peak = demo->readings.value > demo->readings.peak ? demo->readings.value : demo->readings.peak;
    element_invalidate(demo->meter, WORK_PAINT);

    int rows = element_frame(demo->samples).height - 2;
    int scroll = element_scroll(demo->samples);
    if (sample < scroll) {
        element_set_scroll(demo->samples, sample);
    } else if (rows > 0 && sample >= scroll + rows) {
        element_set_scroll(demo->samples, sample - rows + 1);
    }
}

static bool is_char(const Event *event, uint32_t codepoint)
{
    return event->key == KEY_CHAR && !event->ctrl && !event->alt && event->codepoint == codepoint;
}

static bool samples_event(Element self, const Event *event, void *state)
{
    Demo *demo = state;
    if (event->key == KEY_UP || is_char(event, 'k')) {
        select_sample(demo, demo->selected - 1);
        return true;
    }
    if (event->key == KEY_DOWN || is_char(event, 'j')) {
        select_sample(demo, demo->selected + 1);
        return true;
    }
    if (event->key == KEY_MOUSE && event->mouse == MOUSE_PRESS) {
        int row = event->y - 1;
        if (row >= 0 && row < element_frame(self).height - 2) {
            select_sample(demo, row + element_scroll(self));
        }
        return true;
    }
    return false;
}

static bool workspace_event(Element self, const Event *event, void *state)
{
    Demo *demo = state;
    if (is_char(event, 'z')) {
        element_set_z(demo->card_a, element_z(demo->card_a) == 2 ? 0 : 2);
        return true;
    }
    if (is_char(event, 'm')) {
        Element to = element_equal(element_parent(demo->meter), demo->card_a) ? demo->card_b : demo->card_a;
        return element_add(to, demo->meter, nullptr) == ERR_OK;
    }
    if (is_char(event, '?')) {
        return tui_present(demo->help, nullptr) == ERR_OK;
    }
    return false;
}

static bool help_event(Element self, const Event *event, void *state)
{
    if (event->key == KEY_ESCAPE || event->key == KEY_ENTER) {
        tui_dismiss(self.owner);
        return true;
    }
    return false;
}

static bool close_event(Element self, const Event *event, void *state)
{
    if (event->key == KEY_MOUSE && event->mouse == MOUSE_PRESS) {
        tui_dismiss(self.owner);
        return true;
    }
    return false;
}

static Action handle_event(Demo *demo, const Event *event)
{
    if (event->key == KEY_CHAR && event->ctrl && event->codepoint == 'c') {
        return ACTION_QUIT;
    }
    if (event->key == KEY_CHAR && event->ctrl && event->codepoint == 'z') {
        return ACTION_SUSPEND;
    }
    if (is_char(event, 'q')) {
        return ACTION_QUIT;
    }
    tui_dispatch(demo->ui, demo->scratch, event);
    return ACTION_NONE;
}

// ---- the tree ----

static Element attach(Element parent, ElementSpec spec)
{
    Element element = element_create(parent.owner, spec);
    Error result = element_add(parent, element, nullptr);
    assert(result == ERR_OK);
    return element;
}

static Element add_card(Element preview, int x, int y, int z, const char *title)
{
    Element card = attach(preview, (ElementSpec){ .position = TUI_ABSOLUTE, .x = x, .y = y, .z = z,
                                                  .width = tui_cells(22), .height = tui_cells(7),
                                                  .border = BORDER_NORMAL, .opaque = true, .focusable = true });
    attach(card, (ElementSpec){ .height = tui_fit(), .text = S(title), .pass_through = true });
    return card;
}

static Demo *demo_create(Arena *arena, ColorDepth depth)
{
    Demo *demo = arena_push(arena, sizeof *demo);
    demo->scratch = arena_create(0);
    demo->ui = tui_create(arena, depth);
    demo->readings = (Readings){ reading_of(0), reading_of(0) };
    Element root = tui_root(demo->ui);

    Element workspace = attach(root, (ElementSpec){ .flow = FLOW_ROW, .ops = { .event = workspace_event },
                                                    .state = demo });
    demo->samples = attach(workspace, (ElementSpec){ .width = tui_cells(22), .border = BORDER_NORMAL,
                                                     .scroller = true, .focusable = true,
                                                     .ops = { .event = samples_event }, .state = demo });
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        for (int selected = 0; selected < 2; selected++) {
            snprintf(demo->label_text[i][selected], LABEL_BYTES, "%s prøve %02d  %3d", selected ? ">" : " ", i + 1,
                     reading_of(i));
        }
        demo->labels[i] = attach(demo->samples, (ElementSpec){ .height = tui_fit(), .pass_through = true,
                                                               .text = S(demo->label_text[i][i == 0]) });
    }
    Element preview = attach(workspace, (ElementSpec){ .border = BORDER_NORMAL });
    demo->card_a = add_card(preview, 2, 1, 0, "Card A");
    demo->card_b = add_card(preview, 14, 4, 1, "Card B");
    demo->meter = attach(demo->card_a, (ElementSpec){
        .width = tui_fill(), .height = tui_fit(),
        .ops = { .measure = meter_measure, .paint = meter_paint },
        .state = &demo->readings, .pass_through = true,
    });

    attach(root, (ElementSpec){ .height = tui_fit(),
                                .text = S("↑↓/jk select  Tab focus  z raise  m meter  ? help  q quit") });

    demo->help = attach(root, (ElementSpec){ .position = TUI_ABSOLUTE, .hidden = true, .fade = 0.6,
                                             .ops = { .event = help_event } });
    Element dialog = attach(demo->help, (ElementSpec){ .position = TUI_ABSOLUTE, .align_x = ALIGN_CENTER,
                                                       .align_y = ALIGN_CENTER, .width = tui_fit(),
                                                       .height = tui_fit(), .border = BORDER_DOUBLE, .padding = 1,
                                                       .opaque = true });
    attach(dialog, (ElementSpec){ .height = tui_fit(), .text = S("Help") });
    for (size_t i = 0; i < countof(HELP_LINES); i++) {
        attach(dialog, (ElementSpec){ .height = tui_fit(), .text = S(HELP_LINES[i]) });
    }
    attach(dialog, (ElementSpec){ .width = tui_fit(), .height = tui_fit(), .border = BORDER_NORMAL,
                                  .focusable = true, .text = S("Close"), .ops = { .event = close_event } });
    return demo;
}

// draw brings screen up to date: the tree, or below the minimum size only
// the sizes needed and given.
static void draw(Demo *demo, Screen *screen)
{
    int width = screen_width(screen);
    int height = screen_height(screen);
    if (width >= MIN_WIDTH && height >= MIN_HEIGHT) {
        tui_frame(demo->ui, demo->scratch, screen);
        return;
    }
    char lines[3][48];
    snprintf(lines[0], sizeof lines[0], "Terminal too small");
    snprintf(lines[1], sizeof lines[1], "need %d x %d", MIN_WIDTH, MIN_HEIGHT);
    snprintf(lines[2], sizeof lines[2], "have %d x %d", width, height);
    screen_paint_default(screen, (Rect){ 0, 0, width, height }, (Rgb){ 0 });
    for (int i = 0; i < 3; i++) {
        int x = (width - (int)strlen(lines[i])) / 2;
        screen_text(screen, x > 0 ? x : 0, height / 2 - 1 + i, width, S(lines[i]), (Rgb){ 0xd0, 0xd0, 0xd0 },
                    ATTR_DEFAULT_FG);
    }
    // The tree must repaint the whole screen once it fits again.
    element_invalidate(tui_root(demo->ui), WORK_PAINT);
}

// resize_screen resizes screen only when the size changes, since resizing
// discards the picture.
static void resize_screen(Screen *screen, int width, int height)
{
    if (width != screen_width(screen) || height != screen_height(screen)) {
        screen_resize(screen, width, height);
    }
}

// ---- snapshots ----

static bool parse_size(const char *text, char separator, int *width, int *height)
{
    char *end;
    long w = strtol(text, &end, 10);
    if (*end != separator) {
        return false;
    }
    long h = strtol(end + 1, &end, 10);
    *width = (int)w;
    *height = (int)h;
    return *end == '\0' && w > 0 && h > 0 && w <= 1000 && h <= 1000;
}

// event_bytes turns a key: or click: argument into what a terminal would send.
static bool event_bytes(const char *argument, char *out, size_t size)
{
    static const struct {
        const char *name;
        const char *bytes;
    } KEYS[] = {
        { "up", "\x1b[A" }, { "down", "\x1b[B" }, { "tab", "\t" }, { "backtab", "\x1b[Z" },
        { "enter", "\r" },  { "esc", "\x1b" },
    };
    int x;
    int y;
    if (strncmp(argument, "click:", 6) == 0 && parse_size(argument + 6, ',', &x, &y)) {
        snprintf(out, size, "\x1b[<0;%d;%dM", x + 1, y + 1);
        return true;
    }
    if (strncmp(argument, "key:", 4) != 0) {
        return false;
    }
    const char *key = argument + 4;
    for (size_t i = 0; i < countof(KEYS); i++) {
        if (strcmp(key, KEYS[i].name) == 0) {
            snprintf(out, size, "%s", KEYS[i].bytes);
            return true;
        }
    }
    String text = S(key);
    if (text.len == 0 || utf8_count(text) != 1 || !utf8_is_valid(text)) {
        return false;
    }
    snprintf(out, size, "%s", key);
    return true;
}

static Action feed(Demo *demo, String bytes)
{
    while (bytes.len > 0) {
        Event event;
        size_t used;
        input_decode(bytes, true, &event, &used);
        bytes = str_slice(bytes, used, bytes.len);
        Action action = handle_event(demo, &event);
        if (action == ACTION_QUIT) {
            return action;
        }
    }
    return ACTION_NONE;
}

static void print_screen(Screen *screen, Arena *scratch)
{
    for (int y = 0; y < screen_height(screen); y++) {
        ArenaMark mark = arena_mark(scratch);
        StringBuilder line = str_builder_create(scratch, 256);
        size_t kept = 0;
        for (int x = 0; x < screen_width(screen); x++) {
            uint32_t glyph = screen_cell(screen, x, y)->glyph;
            if (glyph != 0) {
                char bytes[UTF8_MAX_BYTES];
                str_builder_append(&line, (String){ bytes, utf8_encode(glyph, bytes) });
                kept = glyph != ' ' ? line.len : kept;
            }
        }
        printf("%.*s\n", (int)kept, line.data);
        arena_release(mark);
    }
}

static int run_snapshot(int argc, char **argv)
{
    int width;
    int height;
    if (argc < 1 || !parse_size(argv[0], 'x', &width, &height)) {
        fprintf(stderr, "layers: --snapshot needs a size such as 80x24\n%s", USAGE);
        return 2;
    }
    Arena *arena = arena_create(0);
    Demo *demo = demo_create(arena, COLOR_DEPTH_NONE);
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, width, height);
    draw(demo, screen);
    int status = 0;
    for (int i = 1; i < argc; i++) {
        char bytes[64];
        if (strncmp(argv[i], "resize:", 7) == 0 && parse_size(argv[i] + 7, 'x', &width, &height)) {
            resize_screen(screen, width, height);
        } else if (!event_bytes(argv[i], bytes, sizeof bytes)) {
            fprintf(stderr, "layers: unknown event %s\n%s", argv[i], USAGE);
            status = 2;
            break;
        } else if (feed(demo, S(bytes)) == ACTION_QUIT) {
            break;
        }
        draw(demo, screen);
    }
    if (status == 0) {
        print_screen(screen, demo->scratch);
    }
    screen_destroy(screen);
    arena_destroy(demo->scratch);
    arena_destroy(arena);
    return status;
}

// ---- the terminal ----

typedef struct {
    Terminal *terminal;
    SignalWatch *watch;
    Screen *screen;
    int frames;
    int fail_after;
} Host;

// wake_on_signal runs on the watch's thread: a stop signal wakes the loop,
// which ends. Nothing else wakes it.
static void wake_on_signal(void *context, Signal received)
{
    terminal_wake(context);
}

[[nodiscard]] static Error terminal_start(Host *host, Err *err)
{
    Error result = terminal_open(&host->terminal, err);
    if (result != ERR_OK) {
        return result;
    }
    result = signal_watch_start(wake_on_signal, host->terminal, &host->watch, err);
    if (result == ERR_OK) {
        result = terminal_write(host->terminal, S(MODES_ON), err);
    }
    TerminalSize size = terminal_size(host->terminal);
    resize_screen(host->screen, size.columns, size.rows);
    return result;
}

// terminal_stop restores every mode the demo turned on and closes the terminal.
static void terminal_stop(Host *host)
{
    if (host->terminal == nullptr) {
        return;
    }
    Error ignored = terminal_write(host->terminal, S(MODES_OFF), nullptr);
    unused(ignored);
    if (host->watch != nullptr) {
        signal_watch_stop(host->watch);
    }
    terminal_close(host->terminal);
    host->terminal = nullptr;
    host->watch = nullptr;
}

// suspend gives the terminal back to the shell, stops the process as Ctrl-Z
// would with the terminal's own handling, and takes the terminal again once
// the shell continues it.
[[nodiscard]] static Error suspend(Host *host, Err *err)
{
    terminal_stop(host);
    raise(SIGTSTP);
    return terminal_start(host, err);
}

[[nodiscard]] static Error present(Demo *demo, Host *host, Err *err)
{
    draw(demo, host->screen);
    ArenaMark mark = arena_mark(demo->scratch);
    StringBuilder out = str_builder_create(demo->scratch, 16384);
    screen_render(host->screen, &out);
    Error result = ERR_OK;
    if (out.len > 0) {
        result = terminal_write(host->terminal, (String){ out.data, out.len }, err);
        host->frames++;
    }
    arena_release(mark);
    if (result == ERR_OK && host->fail_after > 0 && host->frames >= host->fail_after) {
        return err_set(err, ERR_CANCELLED, "failing after %d frames, as --fail-after asks", host->frames);
    }
    return result;
}

// read_events decodes the input that is waiting and handles it. An escape
// sequence cut short waits a moment for its rest before it counts as keys.
static Action read_events(Demo *demo, Host *host)
{
    unsigned char bytes[INPUT_BYTES];
    size_t len = 0;
    while (len < sizeof bytes && terminal_read_byte(host->terminal, 0, &bytes[len])) {
        len++;
    }
    size_t at = 0;
    while (at < len) {
        String rest = { (const char *)bytes + at, len - at };
        Event event;
        size_t used;
        if (!input_decode(rest, false, &event, &used)) {
            if (len < sizeof bytes && terminal_read_byte(host->terminal, ESCAPE_WAIT_MS, &bytes[len])) {
                len++;
                continue;
            }
            input_decode(rest, true, &event, &used);
        }
        at += used;
        Action action = handle_event(demo, &event);
        if (action != ACTION_NONE) {
            return action;
        }
    }
    return ACTION_NONE;
}

[[nodiscard]] static Error run_loop(Demo *demo, Host *host, Err *err)
{
    Error result = present(demo, host, err);
    while (result == ERR_OK) {
        TerminalReady ready = terminal_wait(host->terminal, -1);
        if (ready.woken) {
            return ERR_OK;
        }
        if (ready.resized) {
            TerminalSize size = terminal_size(host->terminal);
            resize_screen(host->screen, size.columns, size.rows);
        }
        Action action = ready.input ? read_events(demo, host) : ACTION_NONE;
        if (action == ACTION_QUIT) {
            return ERR_OK;
        }
        if (action == ACTION_SUSPEND) {
            result = suspend(host, err);
            if (result != ERR_OK) {
                return result;
            }
            screen_invalidate(host->screen);
        }
        result = present(demo, host, err);
    }
    return result;
}

static int run_terminal(int fail_after)
{
    signals_block();
    Arena *arena = arena_create(0);
    ColorDepth depth = color_depth_detect(arena, true);
    Demo *demo = demo_create(arena, depth);
    Host host = { .screen = screen_create(depth), .fail_after = fail_after };
    Err err = { 0 };
    Error result = terminal_start(&host, &err);
    if (result == ERR_OK) {
        result = run_loop(demo, &host, &err);
    }
    terminal_stop(&host);
    screen_destroy(host.screen);
    arena_destroy(demo->scratch);
    arena_destroy(arena);
    if (result != ERR_OK) {
        fprintf(stderr, "layers: %s\n", err.msg);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "--snapshot") == 0) {
        return run_snapshot(argc - 2, argv + 2);
    }
    if (argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        fputs(USAGE, stdout);
        return 0;
    }
    int fail_after = 0;
    if (argc == 3 && strcmp(argv[1], "--fail-after") == 0) {
        char *end;
        long frames = strtol(argv[2], &end, 10);
        fail_after = *end == '\0' && frames > 0 && frames < 1000000 ? (int)frames : -1;
    }
    if (fail_after < 0 || (argc != 1 && fail_after == 0)) {
        fprintf(stderr, "%s", USAGE);
        return 2;
    }
    return run_terminal(fail_after);
}
