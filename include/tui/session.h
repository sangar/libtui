#pragma once

#include "mc/core/arena.h"
#include "mc/core/error.h"
#include "mc/term/input.h"
#include "mc/term/style.h"
#include "tui/screen.h"
#include "tui/tui.h"

// TuiSession runs a UI on the controlling terminal: raw mode, the alternate
// screen, the modes asked for, the signals that end the run, and the screen
// drawn to it. One thread owns it. A Tui runs without one too, as in tests or
// inside another program's loop.
typedef struct TuiSession TuiSession;

// TuiSessionModes are the modes a session turns on besides the alternate
// screen, a hidden cursor and autowrap off: SGR mouse reports, bracketed
// paste, and reports of key releases and of modifiers pressed alone, from a
// terminal that speaks the kitty keyboard protocol.
typedef struct TuiSessionModes {
    bool mouse;
    bool paste;
    bool key_releases;
} TuiSessionModes;

// TuiSessionLoop is what tui_session_run calls, each with context. event
// gets each event and returns whether it took it, dispatching to the tree
// itself; without it the session calls tui_dispatch. A Ctrl-C nothing took
// quits, and a Ctrl-Z nothing took suspends. tick runs after the events
// whenever input, a resize or a wake ends a wait, and every tick_ms when that
// is positive; an error from it ends the run. draw brings the screen up to
// date in place of tui_frame. max_fps caps the frames a second after input, a
// resize, a wake or a tick, 60 when not positive; animate_fps caps them while
// only an animation asks for frames, at most max_fps and max_fps when not
// positive. With background the session asks for the terminal's background
// colour, and calls it if the terminal answers. With images it asks whether
// the terminal shows tui_image_draw's kitty pictures, and calls it with the
// answer if the terminal gives one; until then, take it that they do not
// show. max_size caps the screen on a larger terminal, in each direction it
// is positive.
typedef struct TuiSessionLoop {
    bool (*event)(TuiSession *session, const Event *event, void *context);
    Error (*tick)(TuiSession *session, void *context, Err *err);
    void (*draw)(Screen *screen, void *context);
    void (*background)(TuiSession *session, Rgb background, void *context);
    void (*images)(TuiSession *session, bool shown, void *context);
    void *context;
    int tick_ms;
    int max_fps;
    int animate_fps;
    TuiSize max_size;
} TuiSessionLoop;

// tui_session_open opens the controlling terminal in raw mode and turns on
// the alternate screen, a hidden cursor, autowrap off and modes. The session
// lives in arena. Open it before starting threads: it blocks SIGINT, SIGTERM
// and SIGHUP, which end the run, until tui_session_close gives this thread
// its signal mask back. On error it has given everything back.
[[nodiscard]] Error tui_session_open(Arena *arena, TuiSessionModes modes, TuiSession **session, Err *err);
// tui_session_close turns off every mode the session turned on, gives the
// terminal back as it was, and then the calling thread's signal mask.
void tui_session_close(TuiSession *session);
// tui_session_depth is the colour depth detected for the terminal, for
// tui_create.
ColorDepth tui_session_depth(const TuiSession *session);

// tui_session_run runs ui until tui_session_quit, a Ctrl-C, a signal or an
// error, on a screen at ui's colour depth, the one given to tui_create. After
// each wait it sets ui's time, takes the events, ticks, and draws and writes a
// frame once one is due: at most max_fps a second, or animate_fps while only
// ui's animation asks for one.
[[nodiscard]] Error tui_session_run(TuiSession *session, Tui *ui, TuiSessionLoop loop, Err *err);
// tui_session_quit ends the run at the end of this turn.
void tui_session_quit(TuiSession *session);
// tui_session_wake makes the run take a turn. Any thread may call it until
// tui_session_close.
void tui_session_wake(TuiSession *session);
// tui_session_wake_at makes the run take a turn once clock_monotonic_ns
// reaches at_ms in milliseconds, at once if it has. The earliest time asked
// for counts, until the next turn: a tick that still waits asks again.
void tui_session_wake_at(TuiSession *session, int64_t at_ms);

// tui_session_set_modes turns modes on and off with the next frame.
void tui_session_set_modes(TuiSession *session, TuiSessionModes modes);
// tui_session_write sends escapes the screen does not draw, such as a title.
// They must leave the cursor, the colours and the session's modes alone.
[[nodiscard]] Error tui_session_write(TuiSession *session, String escapes, Err *err);
// tui_session_cell is the size of a cell in pixels, 0 by 0 when the terminal
// does not say.
TuiSize tui_session_cell(const TuiSession *session);
// tui_session_discard_input forgets the input that has arrived and no event
// has handed on, and clears every byte of input the session holds, the
// current event's raw too, as after the user typed a secret.
void tui_session_discard_input(TuiSession *session);
// tui_session_suspend suspends as a Ctrl-Z that nothing takes does, once the
// event being handled returns.
void tui_session_suspend(TuiSession *session);
// tui_session_lend gives the terminal back as it was while run, called once
// with context, uses it, such as for an editor, then takes it again and draws
// everything anew. A Ctrl-C meanwhile is the program's, not the session's.
// Call it from tick, and return the error, which is the terminal's, from that.
[[nodiscard]] Error tui_session_lend(TuiSession *session, void (*run)(void *context), void *context, Err *err);
