#pragma once

#include <stdint.h>

#include "mc/term/input.h"

// What the rest of libtui needs from input.c beyond tui/input.h.

// key_is_char and key_is_ctrl report whether event is codepoint typed alone,
// or with Ctrl.
bool key_is_char(const Event *event, uint32_t codepoint);
bool key_is_ctrl(const Event *event, uint32_t codepoint);
