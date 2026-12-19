// The session: running a UI on a real terminal. Included by main.c.
//
// Each case runs this binary as `tests session <mode>`, on a pseudo-terminal
// or with no terminal at all, and reads what it wrote and how it exited.

enum {
    SESSION_DEADLINE_MS = 5000,
    CHILD_RUN_MS = 300,    // how long the tick and busy children run
    CHILD_TICK_MS = 5,     // the tick child's interval
    CHILD_MAX_FPS = 20,    // the tick, busy and animate children's cap: a frame every 50 ms
    CHILD_ANIMATE_FPS = 2, // the animate child's cap while only animating: a frame every 500 ms
    HOST_WIDTH = 20,
    HOST_HEIGHT = 3,
    HOST_WAKE_MS = 60,
    CHILD_FAILED = 3,      // a check in the child failed
    CHILD_NO_TERMINAL = 2, // the session did not open, and the mask is back
    CHILD_MASK_CHANGED = 4,
};

static const char SESSION_MODES_ON[] = ANSI_ALT_SCREEN_ON ANSI_CURSOR_HIDE ANSI_AUTOWRAP_OFF ANSI_MOUSE_ON ANSI_PASTE_ON;
static const char SESSION_MODES_OFF[] = ANSI_PASTE_OFF ANSI_MOUSE_OFF ANSI_RESET_STYLE ANSI_AUTOWRAP_ON ANSI_CURSOR_SHOW ANSI_ALT_SCREEN_OFF;

// Child is what a session child's callbacks share. Its mode is one of:
//
//   ""        shows "ready" until Ctrl-C or a signal
//   fail      its first tick fails
//   keep      takes Ctrl-C and Ctrl-Z itself and quits on q
//   tick      ticks every CHILD_TICK_MS for CHILD_RUN_MS, capped at CHILD_MAX_FPS
//   busy      as tick, but only a thread waking it every millisecond makes turns
//   mask      starts with SIGHUP and SIGUSR1 blocked and quits from its first draw
//   resize    draws once a second and quits from its second draw
//   animate   animates, and quits at the animation frame after the frame for x
//   depth     detects true colour, draws in 256 colours and quits from its first draw
//   twice     runs twice on the same tree, quitting from each first draw
//   host      does what each key says, as host_event does, on at most HOST_WIDTH by HOST_HEIGHT cells
//   clamp     animates for CHILD_RUN_MS asking for 1000 frames a second, capped at CHILD_MAX_FPS
typedef struct {
    const char *mode;
    TuiSession *session;
    Tui *ui;
    Arena *arena;
    int frames;
    int ticks;
    int64_t started_ms;
    int64_t last_tick_ms;
    int64_t shortest_gap_ms;
    int64_t longest_gap_ms;
    bool saw_q;
    atomic_bool waking;
    ColorDepth detected;
    int64_t key_ms;           // when x came
    int64_t key_frame_ms;     // when the frame after it was drawn
    int64_t last_frame_ms;
    int64_t wake_ms;          // when w asked to be woken
    bool shows_image;
    bool uncapped;            // the host drew on more than its cells
    int64_t animation_gap_ms; // from that frame to the next, which only the animation asks for
} Child;

static int64_t session_clock_ms(void)
{
    return clock_monotonic_ns() / NS_PER_MILLISECOND;
}

static bool child_is(const Child *child, const char *mode)
{
    return strcmp(child->mode, mode) == 0;
}

static bool child_event(TuiSession *session, const Event *event, void *context)
{
    Child *child = context;
    bool control = event->key == KEY_CHAR && event->ctrl;
    if (control && (event->codepoint == 'c' || event->codepoint == 'z')) {
        return true;
    }
    if (event->key == KEY_CHAR && !control && event->codepoint == 'q') {
        child->saw_q = true;
        tui_session_quit(session);
        return true;
    }
    if (event->key == KEY_CHAR && !control && event->codepoint == 'x') {
        child->key_ms = session_clock_ms();
        return true;
    }
    return tui_dispatch(child->ui, child->arena, event);
}

static void host_write(Child *child, String text)
{
    Error written = tui_session_write(child->session, text, nullptr);
    unused(written);
}

static void host_background(TuiSession *session, Rgb background, void *context)
{
    Child *child = context;
    host_write(child, str_format(child->arena, "[background %d]", background.g));
}

static void host_images(TuiSession *session, bool shown, void *context)
{
    host_write(context, shown ? S("[images shown]") : S("[images not shown]"));
}

// host_program says whether the terminal is as a program expects it.
static void host_program(void *context)
{
    Child *child = context;
    const char *const argv[] = { "/bin/sh", "-c", "stty -a | grep -q -- -icanon && echo '[raw]' || echo '[lent]'; kill -INT $PPID; sleep 0.1" };
    int code = 0;
    Error ran = process_run_interactive(child->arena, strlist_of(child->arena, countof(argv), argv), &code, nullptr);
    unused(ran);
}

static bool host_event(TuiSession *session, const Event *event, void *context)
{
    Child *child = context;
    switch (event->key == KEY_CHAR ? event->codepoint : 0) {
    case 'm':
        tui_session_set_modes(session, (TuiSessionModes){ .paste = true, .key_releases = true });
        break;
    case 'l':
        child->key_ms = session_clock_ms();
        break;
    case 's':
        tui_session_suspend(session);
        break;
    case 'i':
        child->shows_image = true;
        break;
    case 'd':
        tui_session_discard_input(session);
        break;
    case 'w':
        child->wake_ms = session_clock_ms() + HOST_WAKE_MS;
        break;
    case 'q':
        child->saw_q = true;
        break;
    default:
        break;
    }
    return true;
}

[[nodiscard]] static Error host_tick(TuiSession *session, void *context, Err *err)
{
    Child *child = context;
    if (child->key_ms != 0) {
        child->key_ms = 0;
        Error lent = tui_session_lend(session, host_program, child, err);
        if (lent != ERR_OK) {
            return lent;
        }
        child->wake_ms = session_clock_ms() + HOST_WAKE_MS;
    }
    if (child->wake_ms != 0 && session_clock_ms() >= child->wake_ms) {
        tui_session_quit(session);
    } else if (child->wake_ms != 0) {
        tui_session_wake_at(session, child->wake_ms);
    }
    return ERR_OK;
}

static void host_draw(Screen *screen, void *context)
{
    Child *child = context;
    child->uncapped = child->uncapped || screen_width(screen) != HOST_WIDTH || screen_height(screen) != HOST_HEIGHT;
    tui_frame(child->ui, child->arena, screen);
    if (child->shows_image) {
        tui_image_draw(screen, (Rect){ 10, 0, 2, 2 }, (TuiImage){ .id = 7, .size = { 1, 1 }, .data = S("png") });
    }
}

[[nodiscard]] static Error child_tick(TuiSession *session, void *context, Err *err)
{
    Child *child = context;
    if (child_is(child, "fail")) {
        return err_set(err, ERR_CANCELLED, "failing as asked");
    }
    int64_t now = session_clock_ms();
    if (child->ticks > 0) {
        int64_t gap = now - child->last_tick_ms;
        child->shortest_gap_ms = child->ticks == 1 || gap < child->shortest_gap_ms ? gap : child->shortest_gap_ms;
        child->longest_gap_ms = gap > child->longest_gap_ms ? gap : child->longest_gap_ms;
    }
    child->ticks++;
    child->last_tick_ms = now;
    if (now - child->started_ms >= CHILD_RUN_MS) {
        tui_session_quit(session);
    }
    return ERR_OK;
}

// time_animate_frames times the frame after x and the animation frame after that, then quits.
static void time_animate_frames(Child *child)
{
    int64_t now = session_clock_ms();
    if (child->key_frame_ms != 0) {
        child->animation_gap_ms = now - child->last_frame_ms;
        tui_session_quit(child->session);
    } else if (child->key_ms != 0) {
        child->key_frame_ms = now;
    }
    child->last_frame_ms = now;
}

static void child_draw(Screen *screen, void *context)
{
    Child *child = context;
    tui_frame(child->ui, child->arena, screen);
    child->frames++;
    bool first_quits = child_is(child, "mask") || child_is(child, "depth");
    if ((first_quits && child->frames == 1) || (child_is(child, "resize") && child->frames == 2) ||
        child_is(child, "twice")) {
        tui_session_quit(child->session);
    }
    if (child_is(child, "animate")) {
        time_animate_frames(child);
    }
    if (child_is(child, "clamp") && session_clock_ms() - child->started_ms >= CHILD_RUN_MS) {
        tui_session_quit(child->session);
    }
}

static void *wake_often(void *argument)
{
    Child *child = argument;
    while (atomic_load(&child->waking)) {
        tui_session_wake(child->session);
        clock_sleep_ms(1);
    }
    return nullptr;
}

static TuiSessionLoop child_loop(Child *child)
{
    TuiSessionLoop loop = { .draw = child_draw, .context = child };
    if (child_is(child, "host")) {
        loop = (TuiSessionLoop){ .event = host_event, .tick = host_tick, .draw = host_draw, .background = host_background,
                                 .images = host_images, .context = child, .max_size = { HOST_WIDTH, HOST_HEIGHT } };
    } else if (child_is(child, "keep")) {
        loop.event = child_event;
    } else if (child_is(child, "fail")) {
        loop.tick = child_tick;
    } else if (child_is(child, "tick")) {
        loop.tick = child_tick;
        loop.tick_ms = CHILD_TICK_MS;
        loop.max_fps = CHILD_MAX_FPS;
    } else if (child_is(child, "busy")) {
        loop.tick = child_tick;
        loop.tick_ms = 10 * SESSION_DEADLINE_MS;
        loop.max_fps = CHILD_MAX_FPS;
    } else if (child_is(child, "resize")) {
        loop.max_fps = 1;
    } else if (child_is(child, "animate")) {
        loop.event = child_event;
        loop.max_fps = CHILD_MAX_FPS;
        loop.animate_fps = CHILD_ANIMATE_FPS;
    } else if (child_is(child, "clamp")) {
        loop.max_fps = CHILD_MAX_FPS;
        loop.animate_fps = 1000;
    }
    return loop;
}

// child_kept_to_its_mode reports whether a run that ended without an error
// did what the child's mode asks of it.
static bool child_kept_to_its_mode(const Child *child)
{
    int frame_cap = CHILD_RUN_MS * CHILD_MAX_FPS / 1000 + 2;
    if (child_is(child, "host")) {
        return !child->uncapped && !child->saw_q;
    }
    if (child_is(child, "keep")) {
        return child->saw_q;
    }
    if (child_is(child, "tick")) {
        return child->ticks >= CHILD_RUN_MS / CHILD_TICK_MS / 3 && child->shortest_gap_ms >= CHILD_TICK_MS - 1 &&
               child->longest_gap_ms <= 100 && child->frames <= frame_cap;
    }
    if (child_is(child, "busy")) {
        return child->ticks >= 50 && child->frames <= frame_cap;
    }
    if (child_is(child, "animate")) {
        return child->key_ms != 0 && child->key_frame_ms - child->key_ms <= 3 * 1000 / CHILD_MAX_FPS &&
               child->animation_gap_ms >= 1000 / CHILD_ANIMATE_FPS - 1000 / CHILD_MAX_FPS;
    }
    if (child_is(child, "depth")) {
        return child->detected == COLOR_DEPTH_TRUE;
    }
    if (child_is(child, "clamp")) {
        return child->frames <= frame_cap;
    }
    return true;
}

static void blocked_signals(sigset_t *blocked)
{
    pthread_sigmask(SIG_BLOCK, nullptr, blocked);
}

static bool same_signals(const sigset_t *a, const sigset_t *b)
{
    for (int signal = 1; signal < 32; signal++) {
        if (sigismember(a, signal) != sigismember(b, signal)) {
            return false;
        }
    }
    return true;
}

// session_child runs `tests session <mode>`, as Child says, and exits 0 when
// the run ended without an error and as its mode asks.
static int session_child(const char *mode)
{
    Child child = { .mode = mode, .arena = arena_create(0) };
    if (child_is(&child, "mask")) {
        sigset_t callers;
        sigemptyset(&callers);
        sigaddset(&callers, SIGHUP);
        sigaddset(&callers, SIGUSR1);
        pthread_sigmask(SIG_SETMASK, &callers, nullptr);
    }
    sigset_t before;
    blocked_signals(&before);
    Err err = { 0 };
    TuiSessionModes modes = { .mouse = true, .paste = true };
    Error opened = ERR_OK;
    if (child_is(&child, "depth")) {
        env_unset(S("NO_COLOR"));
        env_unset(S("FORCE_COLOR"));
        opened = env_set(S("TERM"), S("xterm-256color"), &err);
        if (opened == ERR_OK) {
            opened = env_set(S("COLORTERM"), S("truecolor"), &err);
        }
    }
    if (opened == ERR_OK) {
        opened = tui_session_open(child.arena, modes, &child.session, &err);
    }
    Error result = opened;
    bool kept = true;
    if (opened == ERR_OK) {
        child.detected = tui_session_depth(child.session);
        child.ui = tui_create(child.arena, child_is(&child, "depth") ? COLOR_DEPTH_256 : child.detected);
        tui_set_theme(child.ui, child_is(&child, "depth") ? tui_theme_at(0) : nullptr);
        result = element_add(tui_root(child.ui), element_create(child.ui, (ElementSpec){ .text = S("ready") }), &err);
        if (result == ERR_OK && (child_is(&child, "animate") || child_is(&child, "clamp"))) {
            ElementSpec spinning = { .height = tui_cells(1), .ops = { .paint = spin } };
            result = element_add(tui_root(child.ui), element_create(child.ui, spinning), &err);
        }
        Thread waker;
        bool waking = child_is(&child, "busy") && result == ERR_OK;
        atomic_init(&child.waking, waking);
        if (waking) {
            result = thread_start(&waker, wake_often, &child, &err);
            waking = result == ERR_OK;
        }
        child.started_ms = session_clock_ms();
        if (result == ERR_OK) {
            result = tui_session_run(child.session, child.ui, child_loop(&child), &err);
        }
        if (result == ERR_OK && child_is(&child, "twice")) {
            result = tui_session_run(child.session, child.ui, child_loop(&child), &err);
        }
        if (waking) {
            atomic_store(&child.waking, false);
            thread_join(&waker);
        }
        tui_session_close(child.session);
        kept = child_kept_to_its_mode(&child);
    }
    sigset_t after;
    blocked_signals(&after);
    arena_destroy(child.arena);
    if (!same_signals(&before, &after)) {
        return CHILD_MASK_CHANGED;
    }
    if (opened != ERR_OK) {
        return CHILD_NO_TERMINAL;
    }
    return result != ERR_OK ? 1 : kept ? 0 : CHILD_FAILED;
}

typedef enum { END_ALONE, END_TYPING, END_TERMINATING, END_RESIZING } Ending;

typedef struct {
    String output;
    int exit_code;
} SessionEnd;

// end_session runs `tests session <mode>` on a 40 by 5 pseudo-terminal and,
// once it shows "ready", ends it: by typing typed, with SIGTERM, by resizing
// it to 41 columns and back within its one-second frame, or by leaving it
// alone. It returns what the child wrote and its exit code.
static SessionEnd end_session(Test *test, const char *mode, Ending ending, String typed)
{
    Arena *a = test->arena;
    Err err = { 0 };
    const char *const argv[] = { test->program, "session", mode };
    PtySize size = { .columns = 40, .rows = 5 };
    SessionEnd end = { .exit_code = -1 };
    Pty pty;
    if (pty_spawn(a, strlist_of(a, countof(argv), argv), S(""), (StringList){ 0 }, size, &pty, &err) != ERR_OK) {
        check(test, false, "spawn the session");
        return end;
    }
    StringBuilder output = str_builder_create(a, 4096);
    bool ready = false;
    int64_t deadline = clock_monotonic_ns() + (int64_t)SESSION_DEADLINE_MS * NS_PER_MILLISECOND;
    while (clock_monotonic_ns() < deadline) {
        char buffer[1024];
        size_t got = 0;
        if (pty_read(&pty, 50, buffer, sizeof buffer, &got) == PTY_HANGUP) {
            break;
        }
        str_builder_append(&output, (String){ buffer, got });
        if (ready || !str_contains(str_builder_finish(&output), S("ready"))) {
            continue;
        }
        ready = true;
        if (ending == END_TYPING) {
            check(test, pty_write(&pty, typed, 1000, &err) == ERR_OK, "type to the session");
        } else if (ending == END_TERMINATING) {
            check(test, pty_signal(&pty, PTY_TERMINATE, &err) == ERR_OK, "terminate the session");
        } else if (ending == END_RESIZING) {
            check(test, pty_resize(&pty, (PtySize){ .columns = 41, .rows = 5 }, &err) == ERR_OK, "widen");
            clock_sleep_ms(100);
            check(test, pty_resize(&pty, size, &err) == ERR_OK, "narrow again");
        }
    }
    int signal;
    while (!pty_reap(&pty, &end.exit_code, &signal) && clock_monotonic_ns() < deadline) {
        clock_sleep_ms(10);
    }
    pty_close(&pty);
    end.output = str_builder_finish(&output);
    return end;
}

static size_t count_of(String text, String needle)
{
    size_t count = 0;
    size_t at;
    while (str_find(text, needle, &at)) {
        count++;
        text = str_slice(text, at + needle.len, text.len);
    }
    return count;
}

static void test_session_restores_the_terminal(Test *test)
{
    SessionEnd end = end_session(test, "", END_TYPING, S("\x03"));
    check(test, str_contains(end.output, S(SESSION_MODES_ON)), "the session turns its modes on");
    check(test, end.exit_code == 0, "Ctrl-C ends the run");
    check(test, str_ends_with(end.output, S(SESSION_MODES_OFF)), "every mode is off after Ctrl-C");
    end = end_session(test, "", END_TERMINATING, S(""));
    check(test, end.exit_code == 0, "SIGTERM ends the run");
    check(test, str_ends_with(end.output, S(SESSION_MODES_OFF)), "every mode is off after SIGTERM");
    end = end_session(test, "fail", END_TYPING, S("x"));
    check(test, end.exit_code == 1, "an error from the tick ends the run");
    check(test, str_ends_with(end.output, S(SESSION_MODES_OFF)), "every mode is off after an error");
}

static void test_session_gives_back_the_signal_mask(Test *test)
{
    SessionEnd end = end_session(test, "mask", END_ALONE, S(""));
    check(test, end.exit_code == 0, "the caller's mask is back after close, and draw can quit");
    Arena *a = test->arena;
    const char *const argv[] = { test->program, "session", "mask" };
    ProcessStreamOptions options = { .timeout_ms = SESSION_DEADLINE_MS };
    ProcessResult result = { .exit_code = -1 };
    Error ran = process_run_stream(a, strlist_of(a, countof(argv), argv), options, &result, nullptr);
    check(test, ran == ERR_OK && result.exit_code == CHILD_NO_TERMINAL,
          "the caller's mask is back after an open fails without a terminal");
}

static void test_session_leaves_ctrl_c_and_z_to_the_app(Test *test)
{
    SessionEnd end = end_session(test, "keep", END_TYPING, S("\x03\x1aq"));
    check(test, end.exit_code == 0, "the app takes Ctrl-C and Ctrl-Z, and the run goes on to q");
    check(test, count_of(end.output, S(SESSION_MODES_OFF)) == 1, "nothing suspends");
    end = end_session(test, "", END_TYPING, S("\x1a\x03"));
    check(test, end.exit_code == 0, "a Ctrl-C the app leaves quits");
    check(test, count_of(end.output, S(SESSION_MODES_OFF)) == 2, "a Ctrl-Z the app leaves suspends");
}

static void test_session_ticks_and_wakes_within_its_frame_cap(Test *test)
{
    check(test, end_session(test, "tick", END_ALONE, S("")).exit_code == 0,
          "ticks come at their interval without input, and frames stay within the cap");
    check(test, end_session(test, "busy", END_ALONE, S("")).exit_code == 0,
          "another thread wakes the run before the next tick, and frames stay within the cap");
}

static void test_session_animates_at_its_own_rate(Test *test)
{
    check(test, end_session(test, "animate", END_TYPING, S("x")).exit_code == 0,
          "animation alone draws at animate_fps, and a key brings the next frame at max_fps");
    check(test, end_session(test, "clamp", END_ALONE, S("")).exit_code == 0, "animate_fps stays within max_fps");
}

static void test_session_runs_again_on_the_same_tree(Test *test)
{
    SessionEnd end = end_session(test, "twice", END_ALONE, S(""));
    check(test, end.exit_code == 0, "both runs end");
    check(test, count_of(end.output, S("ready")) == 2, "the second run draws the tree on its new screen");
}

static void test_session_draws_at_the_trees_depth(Test *test)
{
    SessionEnd end = end_session(test, "depth", END_ALONE, S(""));
    check(test, end.exit_code == 0, "the terminal is detected as true colour");
    check(test, str_contains(end.output, S("48;5;")) && !str_contains(end.output, S("48;2;")),
          "the screen draws in the tree's 256 colours");
}

static void test_session_repaints_after_a_resize_and_back(Test *test)
{
    SessionEnd end = end_session(test, "resize", END_RESIZING, S(""));
    check(test, end.exit_code == 0, "the run ends after its second frame");
    check(test, count_of(end.output, S("ready")) == 2, "the second frame shows the tree again");
}

static void test_session_asks_the_terminal(Test *test)
{
    SessionEnd end = end_session(test, "host", END_TYPING,
                                 S("\x1b[?2026;2$y\x1b]11;rgb:ffff/8080/0000\x1b\\\x1b_Gi=31;OK\x1b\\iw"));
    check(test, end.exit_code == 0, "a turn asked for comes without input, on a screen within its cap");
    check(test, str_contains(end.output, S("[background 128]")), "the app hears the background colour");
    check(test, str_contains(end.output, S(REPLY_ASK_GRAPHICS)) && str_contains(end.output, S("[images shown]")),
          "the app hears whether pictures show");
    size_t answered = 0;
    check(test, str_find(end.output, S("[background"), &answered) &&
                    !str_contains(str_slice(end.output, 0, answered), S(ANSI_SYNC_BEGIN)) &&
                    count_of(end.output, S(ANSI_SYNC_BEGIN)) == 1 && count_of(end.output, S(ANSI_SYNC_END)) == 1,
          "a frame is marked whole once the terminal said it holds one");
    check(test, str_contains(end.output, S("\x1b_Ga=d,d=I,i=7,q=2\x1b\\" ANSI_PASTE_OFF)), "pictures are freed before the session ends");
    end = end_session(test, "host", END_TYPING, S("w"));
    check(test, end.exit_code == 0 && !str_contains(end.output, S(ANSI_SYNC_BEGIN)), "a terminal that does not answer is sent no marks");
}

static void test_session_lends_the_terminal(Test *test)
{
    SessionEnd end = end_session(test, "host", END_TYPING, S("mw"));
    check(test, str_contains(end.output, S(ANSI_MOUSE_OFF INPUT_KITTY_KEYS_ON)), "modes change with a frame");
    check(test, str_ends_with(end.output, S(INPUT_KITTY_KEYS_OFF ANSI_PASTE_OFF ANSI_RESET_STYLE ANSI_AUTOWRAP_ON
                                                ANSI_CURSOR_SHOW ANSI_ALT_SCREEN_OFF)),
          "and those on at the end are turned off");
    end = end_session(test, "host", END_TYPING, S("l"));
    check(test, end.exit_code == 0, "a program's Ctrl-C does not end the session");
    check(test, str_contains(end.output, S(ANSI_ALT_SCREEN_OFF "[lent]\r\n" ANSI_ALT_SCREEN_ON)) &&
                    count_of(end.output, S("ready")) == 2,
          "a program gets the terminal as it was, and the screen is drawn again after it");
    end = end_session(test, "host", END_TYPING, S("sw"));
    check(test, end.exit_code == 0 && count_of(end.output, S(SESSION_MODES_OFF)) == 2 && count_of(end.output, S("ready")) == 2,
          "the app can suspend it, and it is drawn again");
    end = end_session(test, "host", END_TYPING, S("wdq"));
    check(test, end.exit_code == 0, "discarded input is not handed on");
}
