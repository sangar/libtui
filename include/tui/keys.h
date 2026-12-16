#pragma once

#include "mc/core/arena.h"
#include "mc/term/input.h"

// Keys that an application's users choose. The application numbers its
// actions, keeps a KeyChords for each, and asks key_action which one an event
// is, so that its hints can name the keys in use.

// KeyChord is a key that can be bound: a named key, or a letter with ctrl as
// KEY_CHAR and its lower-case codepoint. Keys that type are left out, so a
// binding never takes one from a text field.
typedef struct KeyChord {
    Key key;
    uint32_t codepoint;
} KeyChord;

enum { KEY_CHORDS = 4 };

// KeyChords is an action's keys, each of which triggers it. With none it is unbound.
typedef struct KeyChords {
    KeyChord items[KEY_CHORDS];
    size_t count;
} KeyChords;

// key_chord_parse reads a chord as a settings file spells it: "ctrl+" and a
// letter from a to z, or enter, tab, backspace, escape, up, down, left,
// right, home, end, pageup, pagedown, insert or delete.
bool key_chord_parse(String text, KeyChord *chord);
// key_chord_name is that spelling, in arena.
String key_chord_name(Arena *arena, KeyChord chord);
// key_chord_label is how a hint shows chord to people, in arena: "Ctrl-C",
// "Esc" or "Page Up".
String key_chord_label(Arena *arena, KeyChord chord);
// key_chord_matches reports whether event is chord, with or without alt.
bool key_chord_matches(KeyChord chord, const Event *event);

// key_action is the index of the first of count actions that event triggers,
// or count when none does.
size_t key_action(const KeyChords *actions, size_t count, const Event *event);
// key_chords_conflict reports whether two of count actions share a chord, or
// one has it twice, which leaves one out of reach, and stores it and their
// indices.
bool key_chords_conflict(const KeyChords *actions, size_t count, KeyChord *chord, size_t *first, size_t *second);

// key_event_name is what event's key is called, in arena, for passing it to a
// script: a chord's name, or the character typed, after "alt+" with alt held,
// or "shift", "ctrl" or "alt" for a modifier on its own. It is empty for an
// event that is no such key, such as a paste.
String key_event_name(Arena *arena, const Event *event);
