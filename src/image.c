#include "tui/image.h"

#include <math.h>

#include "internal.h"
#include "mc/term/image.h"

// less_distorted is count or one fewer, whichever stretches a picture that
// takes exact cells less.
static int less_distorted(int count, double exact)
{
    if (count <= 1) {
        return count;
    }
    double stretch = fmax(count / exact, exact / count);
    double stretch_fewer = fmax((count - 1) / exact, exact / (count - 1));
    return stretch_fewer < stretch ? count - 1 : count;
}

static int clamp_cells(double cells, int most)
{
    return cells < 1 ? 1 : cells > most ? most : (int)cells;
}

TuiSize tui_image_cells(TuiSize image, TuiSize most, TuiSize cell)
{
    int max_columns = most.width > 1 ? most.width : 1;
    int max_rows = most.height > 1 ? most.height : 1;
    double width_scale = (double)max_columns * cell.width / image.width;
    double height_scale = (double)max_rows * cell.height / image.height;
    double scale = fmin(width_scale, height_scale);
    int columns = clamp_cells(ceil(image.width * scale / cell.width), max_columns);
    int rows = clamp_cells(ceil(image.height * scale / cell.height), max_rows);
    if (width_scale <= height_scale) {
        rows = less_distorted(rows, (double)columns * cell.width * image.height / ((double)image.width * cell.height));
    } else {
        columns = less_distorted(columns, (double)rows * cell.height * image.width / ((double)image.height * cell.width));
    }
    return (TuiSize){ columns, rows };
}

static ImageSlot *slot_of(ImageSlots *slots, uint32_t id)
{
    for (size_t i = 0; i < countof(slots->items); i++) {
        if (slots->items[i].image.id == id) {
            return &slots->items[i];
        }
    }
    return nullptr;
}

bool tui_image_draw(Screen *screen, Rect rect, TuiImage image)
{
    ImageSlots *slots = screen_images(screen);
    ImageSlot *slot = slot_of(slots, image.id);
    slot = slot != nullptr ? slot : slot_of(slots, 0);
    if (slot == nullptr) {
        return false;
    }
    slot->image = image;
    slot->forgotten = false;
    slot->rect = screen_mark_image(screen, rect, slot->rect, (uint8_t)(slot - slots->items + 1));
    return true;
}

void tui_image_forget(Screen *screen, uint32_t id)
{
    ImageSlot *slot = slot_of(screen_images(screen), id);
    if (slot != nullptr) {
        slot->forgotten = true;
    }
}

// part_of is the first rows in a row of the slot's rect whose cells all still
// show it, counted from the rect's first row in y.
static Rect part_of(Screen *screen, const ImageSlot *slot, uint8_t mark)
{
    Rect part = { 0 };
    for (int row = 0; row < slot->rect.height; row++) {
        bool whole = true;
        for (int column = 0; column < slot->rect.width && whole; column++) {
            const Cell *cell = screen_cell(screen, slot->rect.x + column, slot->rect.y + row);
            whole = cell != nullptr && cell->image == mark;
        }
        if (whole) {
            part = part.height > 0 ? part : (Rect){ .y = row, .width = slot->rect.width };
            part.height++;
        } else if (part.height > 0) {
            break;
        }
    }
    return part;
}

void images_resolve(Screen *screen)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        ImageSlot *slot = &slots->items[i];
        if (slot->image.id == 0) {
            continue;
        }
        uint8_t mark = (uint8_t)(i + 1);
        slot->part = part_of(screen, slot, mark);
        bool cut = slot->part.height < slot->rect.height;
        if (slot->forgotten || (cut && slot->image.kind == TUI_IMAGE_ITERM2)) {
            slot->part = (Rect){ 0 };
            screen_unmark_image(screen, slot->rect, mark);
        }
    }
}

// show appends what shows the slot's part of its picture where it is.
static void show(ImageSlot *slot, Arena *scratch, StringBuilder *out)
{
    const TuiImage *image = &slot->image;
    const Rect part = slot->part;
    str_builder_append_format(out, "\x1b[%d;%dH", slot->rect.y + part.y + 1, slot->rect.x + 1);
    if (image->kind == TUI_IMAGE_ITERM2) {
        str_builder_append(out, image_show_iterm2(scratch, image->data, slot->rect.width, slot->rect.height));
        slot->version = image->version;
        return;
    }
    ImagePlacement placement = { .id = image->id, .placement = 1, .columns = slot->rect.width, .rows = slot->rect.height,
                                 .z = image->z < 0 ? IMAGE_UNDER_BACKGROUNDS : 0 };
    bool whole = part.height == slot->rect.height;
    if (!slot->sent || slot->version != image->version) {
        String sent = { 0 };
        if (image->kind == TUI_IMAGE_PNG) {
            sent = image_send_png(scratch, image->id, image->data);
        } else if (image_show_rgb(scratch, image->data, image->size.width, image->size.height, placement, &sent, nullptr) !=
                   ERR_OK) {
            return;
        }
        str_builder_append(out, sent);
        slot->sent = true;
        slot->version = image->version;
        if (whole && image->kind == TUI_IMAGE_RGB) {
            return;
        }
    }
    int top = (int)((int64_t)image->size.height * part.y / slot->rect.height);
    int bottom = (int)((int64_t)image->size.height * (part.y + part.height) / slot->rect.height);
    placement.rows = part.height;
    str_builder_append(out, image_place(scratch, placement, top, bottom > top ? bottom - top : 1));
}

static bool rect_equal(Rect a, Rect b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

void images_render(Screen *screen, Arena *scratch, StringBuilder *out, bool repaint)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        ImageSlot *slot = &slots->items[i];
        if (slot->image.id == 0) {
            continue;
        }
        ArenaMark mark = arena_mark(scratch);
        bool kitty = slot->image.kind != TUI_IMAGE_ITERM2;
        if (slot->forgotten) {
            str_builder_append(out, kitty && slot->sent ? image_delete(scratch, slot->image.id) : S(""));
            *slot = (ImageSlot){ 0 };
            arena_release(mark);
            continue;
        }
        // The terminal may have dropped its pictures with the rest of the screen.
        slot->sent = slot->sent && !repaint;
        bool changed = repaint || !rect_equal(slot->part, slot->shown_part) || !rect_equal(slot->rect, slot->shown_rect) ||
                       slot->version != slot->image.version;
        if (slot->part.height > 0 && changed) {
            show(slot, scratch, out);
        } else if (slot->part.height == 0 && slot->shown_part.height > 0 && kitty) {
            str_builder_append(out, image_hide(scratch, slot->image.id));
        }
        slot->shown_part = slot->part;
        slot->shown_rect = slot->rect;
        arena_release(mark);
    }
}

void images_forget(Screen *screen)
{
    ImageSlots *slots = screen_images(screen);
    for (size_t i = 0; i < countof(slots->items); i++) {
        slots->items[i].forgotten = slots->items[i].image.id != 0;
    }
}
