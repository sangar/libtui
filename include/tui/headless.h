#pragma once

#include "tui/screen.h"
#include "tui/tui.h"

// For tests of programs that draw with libtui, which need no terminal: draw
// into a Screen, set the time by hand and compare what shows.

// screen_snapshot is the picture as text, in arena, laid out so that a diff
// shows what changed: the glyphs, each row ended by | so that no editor trims
// its spaces; a key for each cell's style; and the keys, each with the SGR
// parameters its style renders as at the screen's colour depth. Hyperlinks
// are not in it.
String screen_snapshot(Arena *arena, Screen *screen);

// tui_play draws the frames ui's animation asks for up to until_ms, each at
// its time, as tui_session_run does while nothing else happens; draw and
// context are a TuiSessionLoop's. Draw the first frame yourself, after
// tui_set_time. An animation that asks for every frame gets one a millisecond.
void tui_play(Tui *ui, Screen *screen, int64_t until_ms, void (*draw)(Screen *screen, void *context), void *context);
