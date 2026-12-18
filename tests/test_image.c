// Pictures on a screen. Included by main.c.

static String image_render(Test *test, Screen *screen)
{
    StringBuilder out = str_builder_create(test->arena, 1024);
    screen_render(screen, &out);
    return str_builder_finish(&out);
}

static Screen *image_screen(Test *test, int width, int height)
{
    Screen *screen = screen_create(COLOR_DEPTH_NONE);
    screen_resize(screen, width, height);
    image_render(test, screen);
    return screen;
}

static const TuiImage PNG = { .id = 7, .kind = TUI_IMAGE_PNG, .size = { 40, 80 }, .data = { "png", 3 } };

static void test_image_cells(Test *test)
{
    TuiSize tall = tui_image_cells((TuiSize){ 180, 360 }, (TuiSize){ 60, 30 }, (TuiSize){ 10, 20 });
    check(test, tall.width == 30 && tall.height == 30, "a tall picture fills the rows");
    TuiSize wide = tui_image_cells((TuiSize){ 1000, 10 }, (TuiSize){ 20, 10 }, (TuiSize){ 10, 20 });
    check(test, wide.width == 20 && wide.height == 1, "a very wide one takes a row at least");
}

static void test_image_kitty(Test *test)
{
    Screen *screen = image_screen(test, 10, 8);
    tui_image_draw(screen, (Rect){ 2, 1, 4, 4 }, PNG);
    String first = image_render(test, screen);
    check(test, str_contains(first, S("\x1b[2;3H\x1b_Ga=t,f=100,i=7,")) &&
                    str_ends_with(first, S("\x1b_Ga=p,i=7,p=1,c=4,r=4,y=0,h=80,C=1,q=2\x1b\\")),
          "a picture is sent, then placed at its cells");
    tui_image_draw(screen, (Rect){ 2, 1, 4, 4 }, PNG);
    check(test, image_render(test, screen).len == 0, "nothing is written while it stays");
    screen_paint(screen, (Rect){ 0, 0, 10, 8 }, (Rgb){ 0 });
    tui_image_draw(screen, (Rect){ 2, -1, 4, 4 }, PNG);
    String cut = image_render(test, screen);
    check(test, !str_contains(cut, S("a=t")) && str_ends_with(cut, S("\x1b[1;3H\x1b_Ga=p,i=7,p=1,c=4,r=3,y=20,h=60,C=1,q=2\x1b\\")),
          "moved partly off the screen it is cut, and not sent again");
    screen_text(screen, 5, 1, 4, S("tekst"), (Rgb){ 0 }, 0);
    check(test, str_ends_with(image_render(test, screen), S("r=1,y=20,h=20,C=1,q=2\x1b\\")), "what is drawn over it takes its row and those below");
    screen_paint(screen, (Rect){ 0, 0, 10, 1 }, (Rgb){ 0 });
    screen_paint(screen, (Rect){ 0, 1, 10, 7 }, (Rgb){ 0 });
    check(test, str_ends_with(image_render(test, screen), S("\x1b_Ga=d,d=i,i=7,q=2\x1b\\")), "painted over it is hidden");
    tui_image_draw(screen, (Rect){ 0, 0, 4, 4 }, PNG);
    check(test, !str_contains(image_render(test, screen), S("a=t")), "and comes back without being sent again");
    screen_resize(screen, 12, 8);
    tui_image_draw(screen, (Rect){ 0, 0, 4, 4 }, PNG);
    check(test, str_contains(image_render(test, screen), S("a=t")), "unless the terminal may have lost it");
    tui_image_forget(screen, 7);
    tui_image_draw(screen, (Rect){ 0, 0, 4, 4 }, PNG);
    check(test, image_render(test, screen).len == 0, "one drawn again before the next frame stays");
    tui_image_forget(screen, 7);
    check(test, str_ends_with(image_render(test, screen), S("\x1b_Ga=d,d=I,i=7,q=2\x1b\\")), "a forgotten picture is freed");
    check(test, image_render(test, screen).len == 0, "once");
    screen_destroy(screen);
}

static void test_image_frames(Test *test)
{
    Screen *screen = image_screen(test, 10, 8);
    TuiImage frame = { .id = 9, .kind = TUI_IMAGE_RGB, .size = { 1, 2 }, .data = S("abcdef"), .version = 1 };
    tui_image_draw(screen, (Rect){ 0, 0, 2, 2 }, frame);
    check(test, str_contains(image_render(test, screen), S("\x1b_Ga=T,f=24,o=z,s=1,v=2,i=9,p=1,C=1,q=2,c=2,r=2")), "pixels are sent in their cells");
    tui_image_draw(screen, (Rect){ 0, 0, 2, 2 }, frame);
    check(test, image_render(test, screen).len == 0, "a frame is sent once");
    frame.version = 2;
    tui_image_draw(screen, (Rect){ 0, 0, 2, 2 }, frame);
    String next = image_render(test, screen);
    check(test, str_contains(next, S("\x1b_Ga=T,")) && !str_contains(next, S("a=p")), "the next one replaces it, though no text changed");
    frame.version = 3;
    tui_image_draw(screen, (Rect){ 0, 0, 2, 2 }, frame);
    screen_paint(screen, (Rect){ 0, 0, 10, 8 }, (Rgb){ 0 });
    check(test, !str_contains(image_render(test, screen), S("a=T")), "one that is covered is not sent");
    tui_image_draw(screen, (Rect){ 0, 0, 2, 2 }, frame);
    check(test, str_contains(image_render(test, screen), S("a=T")), "until it shows");
    for (uint32_t id = 10; id < 10 + 63; id++) {
        frame.id = id;
        check(test, tui_image_draw(screen, (Rect){ 0, 0, 1, 1 }, frame), "a screen holds 64 pictures");
    }
    frame.id = 100;
    check(test, !tui_image_draw(screen, (Rect){ 0, 0, 1, 1 }, frame), "and no more");
    screen_destroy(screen);
}

static void test_image_under_text(Test *test)
{
    Screen *screen = image_screen(test, 10, 8);
    TuiImage under = { .id = 11, .kind = TUI_IMAGE_RGB, .size = { 1, 2 }, .data = S("abcdef"), .z = -1 };
    tui_image_draw(screen, (Rect){ 0, 0, 4, 4 }, under);
    screen_paint(screen, (Rect){ 1, 1, 3, 1 }, (Rgb){ 40, 40, 40 });
    screen_text(screen, 2, 1, 1, S("▶"), (Rgb){ 255, 255, 255 }, 0);
    String whole = image_render(test, screen);
    check(test, str_contains(whole, S("▶")) && str_contains(whole, S(",c=4,r=4,z=-1073741825,")) && !str_contains(whole, S("a=p")),
          "a picture under the text stays whole under what is drawn on it, sent with kitty's z");
    tui_image_draw(screen, (Rect){ 0, 0, 4, 4 }, under);
    screen_paint_default(screen, (Rect){ 0, 1, 10, 1 }, (Rgb){ 0 });
    check(test, str_contains(image_render(test, screen), S("\x1b_Ga=p,i=11,p=1,c=4,r=1,z=-1073741825,")),
          "the terminal's own background, which would show it through, cuts it");
    screen_destroy(screen);
}

static void test_image_iterm2(Test *test)
{
    Screen *screen = image_screen(test, 10, 8);
    TuiImage file = { .id = 3, .kind = TUI_IMAGE_ITERM2, .size = { 40, 80 }, .data = S("jpeg") };
    tui_image_draw(screen, (Rect){ 0, 0, 3, 4 }, file);
    check(test, str_contains(image_render(test, screen), S("\x1b]1337;File=inline=1;size=4;width=3;height=4;")), "a file is shown whole");
    screen_paint(screen, (Rect){ 0, 0, 10, 8 }, (Rgb){ 0 });
    tui_image_draw(screen, (Rect){ 0, 1, 3, 4 }, file);
    String moved = image_render(test, screen);
    check(test, str_starts_with(moved, S("\x1b[1;1H\x1b[0m   \x1b[5;1H   ")) && str_contains(moved, S("\x1b[2;1H\x1b]1337;")),
          "moved, it is written over where it no longer is and shown again");
    screen_text(screen, 1, 3, 1, S("æ"), (Rgb){ 0 }, 0);
    String covered = image_render(test, screen);
    check(test, !str_contains(covered, S("1337")) && str_contains(covered, S("\x1b[2;1H")) && str_contains(covered, S("æ")) &&
                    str_contains(covered, S("\x1b[5;1H   ")),
          "covered in part, all of it is written over");
    screen_destroy(screen);
}
