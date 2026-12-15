#include "tui/theme.h"

#include <stddef.h>

#include "mc/encoding/yaml.h"
#include "mc/platform/platform.h"

static const struct {
    const char *name;
    TuiTheme theme;
} THEMES[] = {
    { "tokyo-night",
      {
          .background = { 0x1a, 0x1b, 0x26 },
          .surface = { 0x24, 0x28, 0x3b },
          .border = { 0x3b, 0x42, 0x61 },
          .focus = { 0x7a, 0xa2, 0xf7 },
          .text = { 0xc0, 0xca, 0xf5 },
          .muted = { 0x56, 0x5f, 0x89 },
          .faint = { 0x29, 0x2e, 0x42 },
          .highlight = { 0xff, 0x9e, 0x64 },
          .selection = { 0x2e, 0x3c, 0x64 },
          .success = { 0x9e, 0xce, 0x6a },
          .warning = { 0xe0, 0xaf, 0x68 },
          .error = { 0xf7, 0x76, 0x8e },
          .accents = { { 0x7a, 0xa2, 0xf7 }, { 0xbb, 0x9a, 0xf7 }, { 0x7d, 0xcf, 0xff }, { 0x9e, 0xce, 0x6a },
                       { 0xe0, 0xaf, 0x68 }, { 0xff, 0x9e, 0x64 }, { 0xf7, 0x76, 0x8e }, { 0x2a, 0xc3, 0xde } },
          .ansi = { { 0x15, 0x16, 0x1e }, { 0xf7, 0x76, 0x8e }, { 0x9e, 0xce, 0x6a }, { 0xe0, 0xaf, 0x68 },
                    { 0x7a, 0xa2, 0xf7 }, { 0xbb, 0x9a, 0xf7 }, { 0x7d, 0xcf, 0xff }, { 0xa9, 0xb1, 0xd6 },
                    { 0x41, 0x48, 0x68 }, { 0xff, 0x89, 0x9d }, { 0xb9, 0xf2, 0x7c }, { 0xff, 0x9e, 0x64 },
                    { 0x8d, 0xb0, 0xff }, { 0xc7, 0xa9, 0xff }, { 0xa4, 0xda, 0xff }, { 0xc0, 0xca, 0xf5 } },
      } },
    { "dracula",
      {
          .background = { 0x28, 0x2a, 0x36 },
          .surface = { 0x34, 0x37, 0x46 },
          .border = { 0x44, 0x47, 0x5a },
          .focus = { 0xbd, 0x93, 0xf9 },
          .text = { 0xf8, 0xf8, 0xf2 },
          .muted = { 0x62, 0x72, 0xa4 },
          .faint = { 0x34, 0x37, 0x46 },
          .highlight = { 0xff, 0xb8, 0x6c },
          .selection = { 0x44, 0x47, 0x5a },
          .success = { 0x50, 0xfa, 0x7b },
          .warning = { 0xf1, 0xfa, 0x8c },
          .error = { 0xff, 0x55, 0x55 },
          .accents = { { 0xbd, 0x93, 0xf9 }, { 0xff, 0x79, 0xc6 }, { 0x8b, 0xe9, 0xfd }, { 0x50, 0xfa, 0x7b },
                       { 0xf1, 0xfa, 0x8c }, { 0xff, 0xb8, 0x6c }, { 0xff, 0x55, 0x55 }, { 0x62, 0x72, 0xa4 } },
          .ansi = { { 0x21, 0x22, 0x2c }, { 0xff, 0x55, 0x55 }, { 0x50, 0xfa, 0x7b }, { 0xf1, 0xfa, 0x8c },
                    { 0xbd, 0x93, 0xf9 }, { 0xff, 0x79, 0xc6 }, { 0x8b, 0xe9, 0xfd }, { 0xf8, 0xf8, 0xf2 },
                    { 0x62, 0x72, 0xa4 }, { 0xff, 0x6e, 0x6e }, { 0x69, 0xff, 0x94 }, { 0xff, 0xff, 0xa5 },
                    { 0xd6, 0xac, 0xff }, { 0xff, 0x92, 0xdf }, { 0xa4, 0xff, 0xff }, { 0xff, 0xff, 0xff } },
      } },
    { "nord",
      {
          .background = { 0x2e, 0x34, 0x40 },
          .surface = { 0x3b, 0x42, 0x52 },
          .border = { 0x4c, 0x56, 0x6a },
          .focus = { 0x88, 0xc0, 0xd0 },
          .text = { 0xe5, 0xe9, 0xf0 },
          .muted = { 0x61, 0x6e, 0x88 },
          .faint = { 0x3b, 0x42, 0x52 },
          .highlight = { 0xeb, 0xcb, 0x8b },
          .selection = { 0x43, 0x4c, 0x5e },
          .success = { 0xa3, 0xbe, 0x8c },
          .warning = { 0xeb, 0xcb, 0x8b },
          .error = { 0xbf, 0x61, 0x6a },
          .accents = { { 0x88, 0xc0, 0xd0 }, { 0xb4, 0x8e, 0xad }, { 0x8f, 0xbc, 0xbb }, { 0xa3, 0xbe, 0x8c },
                       { 0xeb, 0xcb, 0x8b }, { 0xd0, 0x87, 0x70 }, { 0x81, 0xa1, 0xc1 }, { 0x5e, 0x81, 0xac } },
          .ansi = { { 0x3b, 0x42, 0x52 }, { 0xbf, 0x61, 0x6a }, { 0xa3, 0xbe, 0x8c }, { 0xeb, 0xcb, 0x8b },
                    { 0x81, 0xa1, 0xc1 }, { 0xb4, 0x8e, 0xad }, { 0x88, 0xc0, 0xd0 }, { 0xe5, 0xe9, 0xf0 },
                    { 0x4c, 0x56, 0x6a }, { 0xbf, 0x61, 0x6a }, { 0xa3, 0xbe, 0x8c }, { 0xeb, 0xcb, 0x8b },
                    { 0x81, 0xa1, 0xc1 }, { 0xb4, 0x8e, 0xad }, { 0x8f, 0xbc, 0xbb }, { 0xec, 0xef, 0xf4 } },
      } },
    { "gruvbox",
      {
          .background = { 0x28, 0x28, 0x28 },
          .surface = { 0x3c, 0x38, 0x36 },
          .border = { 0x50, 0x49, 0x45 },
          .focus = { 0xfa, 0xbd, 0x2f },
          .text = { 0xeb, 0xdb, 0xb2 },
          .muted = { 0x92, 0x83, 0x74 },
          .faint = { 0x3c, 0x38, 0x36 },
          .highlight = { 0xfe, 0x80, 0x19 },
          .selection = { 0x45, 0x40, 0x3c },
          .success = { 0xb8, 0xbb, 0x26 },
          .warning = { 0xfa, 0xbd, 0x2f },
          .error = { 0xfb, 0x49, 0x34 },
          .accents = { { 0x83, 0xa5, 0x98 }, { 0xd3, 0x86, 0x9b }, { 0x8e, 0xc0, 0x7c }, { 0xb8, 0xbb, 0x26 },
                       { 0xfa, 0xbd, 0x2f }, { 0xfe, 0x80, 0x19 }, { 0xfb, 0x49, 0x34 }, { 0x68, 0x9d, 0x6a } },
          .ansi = { { 0x28, 0x28, 0x28 }, { 0xcc, 0x24, 0x1d }, { 0x98, 0x97, 0x1a }, { 0xd7, 0x99, 0x21 },
                    { 0x45, 0x85, 0x88 }, { 0xb1, 0x62, 0x86 }, { 0x68, 0x9d, 0x6a }, { 0xa8, 0x99, 0x84 },
                    { 0x92, 0x83, 0x74 }, { 0xfb, 0x49, 0x34 }, { 0xb8, 0xbb, 0x26 }, { 0xfa, 0xbd, 0x2f },
                    { 0x83, 0xa5, 0x98 }, { 0xd3, 0x86, 0x9b }, { 0x8e, 0xc0, 0x7c }, { 0xeb, 0xdb, 0xb2 } },
      } },
    { "catppuccin",
      {
          .background = { 0x1e, 0x1e, 0x2e },
          .surface = { 0x31, 0x32, 0x44 },
          .border = { 0x45, 0x47, 0x5a },
          .focus = { 0xcb, 0xa6, 0xf7 },
          .text = { 0xcd, 0xd6, 0xf4 },
          .muted = { 0x6c, 0x70, 0x86 },
          .faint = { 0x31, 0x32, 0x44 },
          .highlight = { 0xfa, 0xb3, 0x87 },
          .selection = { 0x3a, 0x3c, 0x55 },
          .success = { 0xa6, 0xe3, 0xa1 },
          .warning = { 0xf9, 0xe2, 0xaf },
          .error = { 0xf3, 0x8b, 0xa8 },
          .accents = { { 0x89, 0xb4, 0xfa }, { 0xcb, 0xa6, 0xf7 }, { 0x89, 0xdc, 0xeb }, { 0xa6, 0xe3, 0xa1 },
                       { 0xf9, 0xe2, 0xaf }, { 0xfa, 0xb3, 0x87 }, { 0xf3, 0x8b, 0xa8 }, { 0x94, 0xe2, 0xd5 } },
          .ansi = { { 0x45, 0x47, 0x5a }, { 0xf3, 0x8b, 0xa8 }, { 0xa6, 0xe3, 0xa1 }, { 0xf9, 0xe2, 0xaf },
                    { 0x89, 0xb4, 0xfa }, { 0xf5, 0xc2, 0xe7 }, { 0x94, 0xe2, 0xd5 }, { 0xba, 0xc2, 0xde },
                    { 0x58, 0x5b, 0x70 }, { 0xf3, 0x8b, 0xa8 }, { 0xa6, 0xe3, 0xa1 }, { 0xf9, 0xe2, 0xaf },
                    { 0x89, 0xb4, 0xfa }, { 0xf5, 0xc2, 0xe7 }, { 0x94, 0xe2, 0xd5 }, { 0xa6, 0xad, 0xc8 } },
      } },
};

size_t tui_theme_count(void)
{
    return countof(THEMES);
}

const TuiTheme *tui_theme_at(size_t index)
{
    return &THEMES[index % countof(THEMES)].theme;
}

const char *tui_theme_name(size_t index)
{
    return THEMES[index % countof(THEMES)].name;
}

bool tui_theme_find(String name, size_t *index)
{
    for (size_t i = 0; i < countof(THEMES); i++) {
        if (str_equal(name, S(THEMES[i].name))) {
            *index = i;
            return true;
        }
    }
    return false;
}

Gradient tui_theme_levels(const TuiTheme *theme)
{
    return (Gradient){ theme->success, theme->warning, theme->error };
}

// THEME_COLORS are the colours of a theme file and where they go in a TuiTheme.
static const struct {
    const char *key;
    size_t offset;
    size_t count;
} THEME_COLORS[] = {
    { "background", offsetof(TuiTheme, background), 1 },
    { "surface", offsetof(TuiTheme, surface), 1 },
    { "border", offsetof(TuiTheme, border), 1 },
    { "focus", offsetof(TuiTheme, focus), 1 },
    { "text", offsetof(TuiTheme, text), 1 },
    { "muted", offsetof(TuiTheme, muted), 1 },
    { "faint", offsetof(TuiTheme, faint), 1 },
    { "highlight", offsetof(TuiTheme, highlight), 1 },
    { "selection", offsetof(TuiTheme, selection), 1 },
    { "success", offsetof(TuiTheme, success), 1 },
    { "warning", offsetof(TuiTheme, warning), 1 },
    { "error", offsetof(TuiTheme, error), 1 },
    { "accents", offsetof(TuiTheme, accents), TUI_ACCENTS },
    { "ansi", offsetof(TuiTheme, ansi), TUI_ANSI },
};

[[nodiscard]] static Error read_color(const Node *node, String key, Rgb *color, Err *err)
{
    if (node->kind != NODE_STRING || !rgb_parse(node->text, color)) {
        return err_set(err, ERR_PARSE, "line %zu: %.*s: expected a colour, like \"#7aa2f7\"", node->line,
                       (int)key.len, key.data);
    }
    return ERR_OK;
}

[[nodiscard]] static Error read_colors(const Node *node, String key, Rgb *colors, size_t count, Err *err)
{
    if (count == 1) {
        return read_color(node, key, colors, err);
    }
    if (node->kind != NODE_SEQUENCE || node->count != count) {
        return err_set(err, ERR_PARSE, "line %zu: %.*s: expected a list of %zu colours", node->line, (int)key.len,
                       key.data, count);
    }
    for (size_t i = 0; i < count; i++) {
        Error e = read_color(node->items[i], key, &colors[i], err);
        if (e != ERR_OK) {
            return e;
        }
    }
    return ERR_OK;
}

static bool theme_color_named(String key, size_t *index)
{
    for (size_t i = 0; i < countof(THEME_COLORS); i++) {
        if (str_equal(key, S(THEME_COLORS[i].key))) {
            *index = i;
            return true;
        }
    }
    return false;
}

Error tui_theme_parse(Arena *arena, String text, TuiTheme *theme, Err *err)
{
    Node *root;
    Error parsed = yaml_parse(arena, text, &root, err);
    if (parsed != ERR_OK) {
        return parsed;
    }
    if (root->kind != NODE_MAPPING) {
        return err_set(err, ERR_PARSE, "line %zu: expected colours, like background: \"#1a1b26\"", root->line);
    }
    bool seen[countof(THEME_COLORS)] = { 0 };
    for (size_t i = 0; i < root->entry_count; i++) {
        String key = root->entries[i].key;
        size_t index;
        if (!theme_color_named(key, &index)) {
            continue;
        }
        Rgb *colors = (Rgb *)((char *)theme + THEME_COLORS[index].offset);
        Error e = read_colors(root->entries[i].value, key, colors, THEME_COLORS[index].count, err);
        if (e != ERR_OK) {
            return e;
        }
        seen[index] = true;
    }
    for (size_t i = 0; i < countof(THEME_COLORS); i++) {
        if (!seen[i]) {
            return err_set(err, ERR_PARSE, "no %s colour", THEME_COLORS[i].key);
        }
    }
    return ERR_OK;
}

// load reads and parses the theme file at path, handing back its text.
[[nodiscard]] static Error load(Arena *arena, String path, TuiTheme *theme, String *text, Err *err)
{
    Error e = file_read_all(arena, path, text, err);
    if (e == ERR_OK) {
        e = tui_theme_parse(arena, *text, theme, err);
    }
    if (e != ERR_OK) {
        return err_wrap(err, e, "%.*s", (int)path.len, path.data);
    }
    return ERR_OK;
}

Error tui_theme_load(Arena *arena, String path, TuiTheme *theme, Err *err)
{
    String text;
    return load(arena, path, theme, &text, err);
}

Error tui_theme_file_reload(Arena *arena, TuiThemeFile *file, TuiTheme *theme, bool *reloaded, String *text,
                            Err *err)
{
    *reloaded = false;
    FileInfo info = { 0 };
    Error e = file_info_follow(file->path, &info, err);
    if (e != ERR_OK || !info.exists || info.mtime_ns == file->mtime_ns) {
        return e;
    }
    file->mtime_ns = info.mtime_ns;
    TuiTheme read = { 0 };
    String contents;
    e = load(arena, file->path, &read, &contents, err);
    if (e != ERR_OK) {
        return e;
    }
    *theme = read;
    *reloaded = true;
    if (text != nullptr) {
        *text = contents;
    }
    return ERR_OK;
}
