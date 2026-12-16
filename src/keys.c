#include "tui/keys.h"

#include "mc/core/base.h"
#include "mc/text/utf8.h"

static const struct {
    Key key;
    const char *name;
    const char *label;
} NAMED_KEYS[] = {
    { KEY_ENTER, "enter", "Enter" },       { KEY_TAB, "tab", "Tab" },
    { KEY_BACKSPACE, "backspace", "Backspace" }, { KEY_ESCAPE, "escape", "Esc" },
    { KEY_UP, "up", "Up" },                { KEY_DOWN, "down", "Down" },
    { KEY_LEFT, "left", "Left" },          { KEY_RIGHT, "right", "Right" },
    { KEY_HOME, "home", "Home" },          { KEY_END, "end", "End" },
    { KEY_PAGE_UP, "pageup", "Page Up" },  { KEY_PAGE_DOWN, "pagedown", "Page Down" },
    { KEY_INSERT, "insert", "Insert" },    { KEY_DELETE, "delete", "Delete" },
};

static bool is_letter(uint32_t codepoint)
{
    return codepoint >= 'a' && codepoint <= 'z';
}

static bool chord_equal(KeyChord a, KeyChord b)
{
    return a.key == b.key && a.codepoint == b.codepoint;
}

bool key_chord_parse(String text, KeyChord *chord)
{
    String letter = str_trim_prefix(text, S("ctrl+"));
    if (letter.len == 1 && text.len > 1 && is_letter((unsigned char)letter.data[0])) {
        *chord = (KeyChord){ KEY_CHAR, (unsigned char)letter.data[0] };
        return true;
    }
    for (size_t i = 0; i < countof(NAMED_KEYS); i++) {
        if (str_equal(text, S(NAMED_KEYS[i].name))) {
            *chord = (KeyChord){ .key = NAMED_KEYS[i].key };
            return true;
        }
    }
    return false;
}

String key_chord_name(Arena *arena, KeyChord chord)
{
    if (chord.key == KEY_CHAR) {
        return str_format(arena, "ctrl+%c", (char)chord.codepoint);
    }
    for (size_t i = 0; i < countof(NAMED_KEYS); i++) {
        if (NAMED_KEYS[i].key == chord.key) {
            return S(NAMED_KEYS[i].name);
        }
    }
    return (String){ 0 };
}

String key_chord_label(Arena *arena, KeyChord chord)
{
    if (chord.key == KEY_CHAR) {
        return str_format(arena, "Ctrl-%c", (char)(chord.codepoint - 'a' + 'A'));
    }
    for (size_t i = 0; i < countof(NAMED_KEYS); i++) {
        if (NAMED_KEYS[i].key == chord.key) {
            return S(NAMED_KEYS[i].label);
        }
    }
    return (String){ 0 };
}

bool key_chord_matches(KeyChord chord, const Event *event)
{
    return chord.key == event->key && (chord.key != KEY_CHAR || (event->ctrl && event->codepoint == chord.codepoint));
}

size_t key_action(const KeyChords *actions, size_t count, const Event *event)
{
    for (size_t action = 0; action < count; action++) {
        for (size_t i = 0; i < actions[action].count; i++) {
            if (key_chord_matches(actions[action].items[i], event)) {
                return action;
            }
        }
    }
    return count;
}

bool key_chords_conflict(const KeyChords *actions, size_t count, KeyChord *chord, size_t *first, size_t *second)
{
    for (size_t a = 0; a < count; a++) {
        for (size_t i = 0; i < actions[a].count; i++) {
            for (size_t b = a; b < count; b++) {
                for (size_t j = b == a ? i + 1 : 0; j < actions[b].count; j++) {
                    if (chord_equal(actions[a].items[i], actions[b].items[j])) {
                        *chord = actions[a].items[i];
                        *first = a;
                        *second = b;
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

String key_event_name(Arena *arena, const Event *event)
{
    if (event->key == KEY_SHIFT || event->key == KEY_CTRL || event->key == KEY_ALT) {
        return event->key == KEY_SHIFT ? S("shift") : event->key == KEY_CTRL ? S("ctrl") : S("alt");
    }
    String name = { 0 };
    char bytes[UTF8_MAX_BYTES];
    if (event->key != KEY_CHAR) {
        name = key_chord_name(arena, (KeyChord){ .key = event->key });
    } else if (event->ctrl && is_letter(event->codepoint)) {
        name = key_chord_name(arena, (KeyChord){ KEY_CHAR, event->codepoint });
    } else if (!event->ctrl && event->codepoint >= 0x20 && event->codepoint != 0x7f) {
        name = str_copy(arena, (String){ bytes, utf8_encode(event->codepoint, bytes) });
    }
    return name.len > 0 && event->alt ? str_concat(arena, S("alt+"), name) : name;
}
