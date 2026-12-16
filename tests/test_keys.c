// Bindable keys. Included by main.c.

static void test_key_chords_read_back(Test *test)
{
    static const char *const names[] = { "ctrl+a", "ctrl+z", "enter", "tab", "backspace", "escape", "up", "down", "left",
                                         "right", "home", "end", "pageup", "pagedown", "insert", "delete" };
    for (size_t i = 0; i < countof(names); i++) {
        KeyChord chord = { 0 };
        check(test, key_chord_parse(S(names[i]), &chord), "parse a key");
        check_str(test, key_chord_name(test->arena, chord), S(names[i]), "it is spelled as it was read");
    }
    static const char *const wrong[] = { "", "a", "ctrl+", "ctrl+A", "ctrl+1", "ctrl+æ", "ctrl+aa", "Enter", "alt+a", "space" };
    for (size_t i = 0; i < countof(wrong); i++) {
        KeyChord chord = { 0 };
        check(test, !key_chord_parse(S(wrong[i]), &chord), wrong[i]);
    }
    check_str(test, key_chord_label(test->arena, (KeyChord){ KEY_CHAR, 'c' }), S("Ctrl-C"), "a label for a letter");
    check_str(test, key_chord_label(test->arena, (KeyChord){ .key = KEY_PAGE_UP }), S("Page Up"), "and for a named key");
}

static void test_key_actions(Test *test)
{
    enum { SEND, STOP, UNBOUND, ACTIONS };
    KeyChords actions[ACTIONS] = { [SEND] = { { { .key = KEY_ENTER }, { KEY_CHAR, 's' } }, 2 },
                                   [STOP] = { { { KEY_CHAR, 'c' } }, 1 } };
    Event ctrl_s = { .key = KEY_CHAR, .codepoint = 's', .base = 's', .ctrl = true };
    Event ctrl_c = { .key = KEY_CHAR, .codepoint = 'c', .base = 'c', .ctrl = true };
    Event s = char_of('s');
    check(test, key_action(actions, ACTIONS, &ctrl_s) == SEND && key_action(actions, ACTIONS, &ctrl_c) == STOP,
          "each of an action's keys triggers it");
    check(test, key_action(actions, ACTIONS, &s) == ACTIONS, "a letter without ctrl triggers nothing");
    KeyChord chord = { 0 };
    size_t first = 0;
    size_t second = 0;
    check(test, !key_chords_conflict(actions, ACTIONS, &chord, &first, &second), "no key is bound twice");
    actions[UNBOUND] = (KeyChords){ { { .key = KEY_TAB }, { KEY_CHAR, 'c' } }, 2 };
    check(test, key_chords_conflict(actions, ACTIONS, &chord, &first, &second) && chord.codepoint == 'c' && first == STOP &&
                    second == UNBOUND,
          "a key of two actions is found with both");
    actions[UNBOUND] = (KeyChords){ { { .key = KEY_TAB }, { .key = KEY_TAB } }, 2 };
    check(test, key_chords_conflict(actions, ACTIONS, &chord, &first, &second) && first == UNBOUND && second == UNBOUND,
          "and so is one listed twice");
}

static void test_key_event_names(Test *test)
{
    const struct {
        Event event;
        const char *name;
    } cases[] = {
        { { .key = KEY_CHAR, .codepoint = U'å' }, "å" },
        { { .key = KEY_CHAR, .codepoint = 'x', .ctrl = true }, "ctrl+x" },
        { { .key = KEY_CHAR, .codepoint = 'x', .alt = true }, "alt+x" },
        { { .key = KEY_ENTER, .alt = true }, "alt+enter" },
        { { .key = KEY_SHIFT }, "shift" },
        { { .key = KEY_CHAR, .codepoint = '1', .ctrl = true }, "" },
        { { .key = KEY_BACKTAB, .alt = true }, "" },
        { { .key = KEY_PASTE }, "" },
    };
    for (size_t i = 0; i < countof(cases); i++) {
        check_str(test, key_event_name(test->arena, &cases[i].event), S(cases[i].name), "what a script is told");
    }
}
