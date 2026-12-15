// Themes: the five libtui ships, theme files and following one.

// THEME_KEYS are the colours of a theme file, as a reader of the format
// would list them, and where each is in a TuiTheme.
static const struct {
    const char *key;
    size_t offset;
    size_t count;
} THEME_KEYS[] = {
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

static void append_color(StringBuilder *yaml, Rgb color)
{
    str_builder_append_format(yaml, "\"#%02x%02x%02x\"", color.r, color.g, color.b);
}

// theme_yaml writes theme as a theme file without the colour named left_out,
// then an application's own key.
static String theme_yaml(Arena *arena, const TuiTheme *theme, const char *left_out)
{
    StringBuilder yaml = str_builder_create(arena, 1024);
    for (size_t i = 0; i < countof(THEME_KEYS); i++) {
        if (left_out != nullptr && strcmp(THEME_KEYS[i].key, left_out) == 0) {
            continue;
        }
        const Rgb *colors = (const Rgb *)((const char *)theme + THEME_KEYS[i].offset);
        str_builder_append_format(&yaml, "%s: ", THEME_KEYS[i].key);
        if (THEME_KEYS[i].count == 1) {
            append_color(&yaml, colors[0]);
        } else {
            for (size_t c = 0; c < THEME_KEYS[i].count; c++) {
                str_builder_append(&yaml, S(c == 0 ? "[" : ", "));
                append_color(&yaml, colors[c]);
            }
            str_builder_append(&yaml, S("]"));
        }
        str_builder_append(&yaml, S("\n"));
    }
    str_builder_append(&yaml, S("memory: [\"#94e2d5\", \"#89b4fa\", \"#f5c2e7\"]\n"));
    return str_builder_finish(&yaml);
}

static bool theme_equal(const TuiTheme *a, const TuiTheme *b)
{
    return memcmp(a, b, sizeof *a) == 0;
}

static void test_themes_read_back(Test *test)
{
    check(test, tui_theme_count() == 5, "five themes");
    for (size_t i = 0; i < tui_theme_count(); i++) {
        size_t found = SIZE_MAX;
        check(test, tui_theme_find(S(tui_theme_name(i)), &found) && found == i, tui_theme_name(i));
        TuiTheme read = { 0 };
        Err err = { 0 };
        Error parsed = tui_theme_parse(test->arena, theme_yaml(test->arena, tui_theme_at(i), nullptr), &read, &err);
        check(test, parsed == ERR_OK, err.msg);
        check(test, theme_equal(&read, tui_theme_at(i)), "a theme file holds every colour");
    }
    size_t found;
    check(test, !tui_theme_find(S("solarized"), &found), "no theme by another name");
    Gradient levels = tui_theme_levels(tui_theme_at(0));
    check(test, rgb_equal(levels.start, tui_theme_at(0)->success) && rgb_equal(levels.end, tui_theme_at(0)->error),
          "levels run from success to error");
}

static void test_theme_file_needs_every_colour(Test *test)
{
    TuiTheme read = { 0 };
    Err err = { 0 };
    Error parsed = tui_theme_parse(test->arena, theme_yaml(test->arena, tui_theme_at(0), "error"), &read, &err);
    check(test, parsed == ERR_PARSE, "a missing colour");
    check_str(test, S(err.msg), S("no error colour"), "it names the colour");
    parsed = tui_theme_parse(test->arena, S("background: \"#1a1b26\"\nsurface: blue\n"), &read, &err);
    check(test, parsed == ERR_PARSE, "a colour that is not one");
    check_str(test, S(err.msg), S("line 2: surface: expected a colour, like \"#7aa2f7\""), "it says where");
}

// rewrite writes text to path as changed at mtime_ns.
static void rewrite(Test *test, String path, String text, int64_t mtime_ns)
{
    check(test, file_write_all(path, text, 0644, nullptr) == ERR_OK, "write the theme file");
    check(test, file_set_mtime(path, mtime_ns, nullptr) == ERR_OK, "date the theme file");
}

static void test_theme_file_reloads_when_changed(Test *test)
{
    String dir;
    check(test, dir_create_temp(test->arena, S("libtui-theme-"), &dir, nullptr) == ERR_OK, "a temporary folder");
    TuiThemeFile file = { .path = path_join(test->arena, dir, S("theme.yml")) };
    TuiTheme theme = *tui_theme_at(0);
    bool reloaded = true;
    String text = { 0 };
    Err err = { 0 };
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_OK, err.msg);
    check(test, !reloaded && theme_equal(&theme, tui_theme_at(0)), "a missing file is no change");

    rewrite(test, file.path, theme_yaml(test->arena, tui_theme_at(1), nullptr), 1'000'000'000);
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_OK, err.msg);
    check(test, reloaded && theme_equal(&theme, tui_theme_at(1)), "a new file is read");
    check(test, str_contains(text, S("memory:")), "with its text for the application");
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_OK, err.msg);
    check(test, !reloaded, "an unchanged file is not read again");
    check(test, file_remove(file.path, nullptr) == ERR_OK, "remove the theme file");
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_OK, err.msg);
    check(test, !reloaded && theme_equal(&theme, tui_theme_at(1)), "nor one that went away");

    rewrite(test, file.path, S("background: ["), 2'000'000'000);
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_PARSE,
          "a broken file is an error");
    check(test, !reloaded && theme_equal(&theme, tui_theme_at(1)), "that leaves the theme");
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, &text, &err) == ERR_OK, err.msg);
    check(test, !reloaded, "once");

    rewrite(test, file.path, theme_yaml(test->arena, tui_theme_at(2), nullptr), 3'000'000'000);
    check(test, tui_theme_file_reload(test->arena, &file, &theme, &reloaded, nullptr, &err) == ERR_OK, err.msg);
    check(test, reloaded && theme_equal(&theme, tui_theme_at(2)), "a fixed file is read");
    check(test, dir_remove_all(dir, nullptr) == ERR_OK, "remove the folder");
}
