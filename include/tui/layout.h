#pragma once

#include "tui/tui.h"

// element_frame is the element's rectangle in its parent's content
// coordinates, border and padding included, as of the last layout.
Rect element_frame(Element element);
// element_bounds is where the element is on the screen, as of the last
// frame or pointer event.
Rect element_bounds(Element element);
