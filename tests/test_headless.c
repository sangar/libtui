// Headless screens. Included by main.c.

static void test_snapshot(Test *test)
{
    Screen *screen = screen_create(COLOR_DEPTH_TRUE);
    screen_resize(screen, 4, 2);
    screen_paint(screen, (Rect){ 0, 0, 4, 2 }, rgb_hex(0x000000));
    screen_text(screen, 0, 0, 4, S("ø界"), rgb_hex(0xffffff), ATTR_BOLD);
    screen_text(screen, 0, 1, 1, S("x"), rgb_hex(0xffffff), ATTR_DEFAULT_FG);
    check_str(test, screen_snapshot(test->arena, screen),
              S("ø界 |\nx   |\n\naaab\ncbbb\n\n"
                "a 1;38;2;255;255;255;48;2;0;0;0\nb 38;2;0;0;0;48;2;0;0;0\nc 39;48;2;0;0;0\n"),
              "glyphs, a key for each style, and the styles");
    screen_set_depth(screen, COLOR_DEPTH_NONE);
    check_str(test, screen_snapshot(test->arena, screen), S("ø界 |\nx   |\n\naaab\nbbbb\n\na 1\nb 0\n"),
              "without colours only attributes differ");
    screen_destroy(screen);
}

// Steps is an element that changes every 100 ms until 300, and the times it was drawn at.
typedef struct {
    Fixture *fixture;
    int64_t drawn[8];
    size_t count;
} Steps;

static void paint_steps(Canvas *canvas, const void *state)
{
    const Steps *steps = state;
    int64_t now = tui_now_ms(steps->fixture->ui);
    canvas_animate_at(canvas, now + 5000);
    if (now < 300) {
        canvas_animate_at(canvas, (now / 100 + 1) * 100);
    }
}

static void draw_steps(Screen *screen, void *context)
{
    Steps *steps = context;
    steps->drawn[steps->count % countof(steps->drawn)] = tui_now_ms(steps->fixture->ui);
    steps->count++;
    frame(steps->fixture);
}

static void test_frames_at_a_time(Test *test)
{
    Fixture f = fixture_start(4, 1);
    Steps steps = { .fixture = &f };
    check(test, tui_next_frame_ms(f.ui) == INT64_MAX, "nothing asks before the first frame");
    add(test, f.root, (ElementSpec){ .ops = { .paint = paint_steps }, .state = &steps });
    tui_set_time(f.ui, 50);
    frame(&f);
    check(test, tui_animating(f.ui) && tui_next_frame_ms(f.ui) == 100, "the earliest time asked for counts");
    tui_set_time(f.ui, 99);
    check(test, !frame(&f), "nothing is painted before it");
    tui_play(f.ui, f.screen, 1000, draw_steps, &steps);
    check(test, steps.count == 3 && steps.drawn[0] == 100 && steps.drawn[1] == 200 && steps.drawn[2] == 300,
          "playing draws at each time asked for, and stops when the next is later");
    check(test, tui_next_frame_ms(f.ui) == 5300, "which is still asked for");
    fixture_end(&f);
}

static void test_depth_changes(Test *test)
{
    Fixture f = fixture_in(2, 1, COLOR_DEPTH_TRUE);
    add(test, f.root, (ElementSpec){ .text = S("x") });
    frame(&f);
    StringBuilder out = str_builder_create(test->arena, 64);
    screen_render(f.screen, &out);
    tui_set_depth(f.ui, COLOR_DEPTH_NONE);
    screen_set_depth(f.screen, COLOR_DEPTH_NONE);
    check(test, frame(&f), "a new depth paints again");
    out = str_builder_create(test->arena, 64);
    screen_render(f.screen, &out);
    check(test, str_contains(str_builder_finish(&out), S("x")) && !str_contains(str_builder_finish(&out), S("38;")),
          "every cell, without colours");
    tui_set_depth(f.ui, COLOR_DEPTH_NONE);
    check(test, !frame(&f), "the same depth does not");
    fixture_end(&f);
}
