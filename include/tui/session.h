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
// screen, a hidden cursor and autowrap off: SGR mouse reports and bracketed
// paste.
typedef struct TuiSessionModes {
    bool mouse;
    bool paste;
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
// positive.
typedef struct TuiSessionLoop {
    bool (*event)(TuiSession *session, const Event *event, void *context);
    Error (*tick)(TuiSession *session, void *context, Err *err);
    void (*draw)(Screen *screen, void *context);
    void *context;
    int tick_ms;
    int max_fps;
    int animate_fps;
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
