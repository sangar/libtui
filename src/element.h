#pragma once

#include "tui/element.h"

// What the rest of libtui needs from element.c beyond tui/element.h.

// node_shown reports whether element and its ancestors are visible and it is
// attached to the root.
bool node_shown(Element element);
bool node_attached(Element element);

// element_within reports whether element is ancestor or inside it.
bool element_within(Element element, Element ancestor);
