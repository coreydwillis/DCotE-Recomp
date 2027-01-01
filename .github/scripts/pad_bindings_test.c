/* MIT License - Copyright (c) 2026 Corey Willis */
#include <stdio.h>
#include "../../CoC-Recomp/pad_bindings.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    int b[PAD_BTN_COUNT];
    pad_bindings_default(b);
    CHECK(pad_bindings_are_default(b));
    CHECK(b[PAD_BTN_A] == PAD_ACT_USE && b[PAD_BTN_Y] == PAD_ACT_JUMP && b[PAD_BTN_RB] == PAD_ACT_NEXT_SLOT);
    CHECK(pad_action_buttons(b, PAD_ACT_JUMP, 0xFFFF) == 0x8000);
    CHECK(pad_action_buttons(b, PAD_ACT_JUMP, 0x1000) == 0);        /* Y is not held */
    b[PAD_BTN_A] = PAD_ACT_JUMP;                                    /* A and Y both jump */
    CHECK(pad_action_buttons(b, PAD_ACT_JUMP, 0x9000) == 0x9000);
    CHECK(pad_action_buttons(b, PAD_ACT_USE, 0xFFFF) == 0);
    CHECK(!pad_bindings_are_default(b));
    CHECK(pad_bindings_clean(PAD_BTN_A, 99) == PAD_ACT_USE);
    CHECK(pad_bindings_clean(PAD_BTN_A, -1) == PAD_ACT_USE);
    CHECK(pad_bindings_clean(PAD_BTN_A, PAD_ACT_NONE) == PAD_ACT_NONE);
    CHECK(pad_button_mask(PAD_BTN_COUNT) == 0);
    CHECK(pad_action_buttons(b, PAD_ACT_NONE, 0xFFFF) == 0);

    if (fails) return 1;
    printf("pad_bindings_test: all passed\n");
    return 0;
}
