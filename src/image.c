#include "tui/image.h"

#include <math.h>

#include "screen.h"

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
