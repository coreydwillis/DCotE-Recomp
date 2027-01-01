/* Tests of src/asi/touchpad_buttons.h. Build: cc -std=c99 -Wall -Wextra -Werror -o t tests/touchpad_buttons_test.c */
#include "../../CoC-Recomp/touchpad_buttons.h"
#include <stdio.h>

static int fails;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL  %s\n", what); fails++; } }

int main(void)
{
    TouchpadButtons t;
    unsigned all = 0;
    int a;
    touchpad_buttons_reset(&t);
    check(touchpad_buttons_update(&t, 0, 1, 100) == TOUCHPAD_NONE, "no click is no button");
    check(touchpad_buttons_update(&t, 1, 1, 100) == TOUCHPAD_LEFT, "a click on the left half is the left button");
    check(touchpad_buttons_update(&t, 1, 1, 1800) == TOUCHPAD_LEFT, "a finger that slides keeps the side");
    check(touchpad_buttons_update(&t, 0, 0, 0) == TOUCHPAD_NONE, "letting go releases it");
    check(touchpad_buttons_update(&t, 1, 1, 1800) == TOUCHPAD_RIGHT, "a click on the right half is the right button");
    touchpad_buttons_update(&t, 0, 0, 0);
    check(touchpad_buttons_update(&t, 1, 1, 960) == TOUCHPAD_NONE, "the middle does nothing");
    check(touchpad_buttons_update(&t, 1, 1, 100) == TOUCHPAD_NONE, "and keeps doing nothing while held");
    touchpad_buttons_update(&t, 0, 0, 0);
    check(touchpad_buttons_update(&t, 1, 0, 100) == TOUCHPAD_NONE, "a click with no finger does nothing");
    touchpad_buttons_update(&t, 0, 0, 0);
    check(touchpad_buttons_update(&t, 1, 1, 863) == TOUCHPAD_LEFT, "just outside the middle on the left");
    touchpad_buttons_update(&t, 0, 0, 0);
    check(touchpad_buttons_update(&t, 1, 1, 1057) == TOUCHPAD_RIGHT, "just outside the middle on the right");

    check(touchpad_side_mask(TOUCHPAD_LEFT, TOUCHPAD_ACT_BACK, TOUCHPAD_ACT_START) == 0x0020, "left is Back");
    check(touchpad_side_mask(TOUCHPAD_RIGHT, TOUCHPAD_ACT_BACK, TOUCHPAD_ACT_START) == 0x0010, "right is Start");
    check(touchpad_side_mask(TOUCHPAD_RIGHT, TOUCHPAD_ACT_BACK, TOUCHPAD_ACT_Y) == 0x8000, "a side can be set to Y");
    check(touchpad_side_mask(TOUCHPAD_NONE, TOUCHPAD_ACT_BACK, TOUCHPAD_ACT_START) == 0, "no side is no button");
    check(touchpad_action_mask(TOUCHPAD_ACT_NONE) == 0 && touchpad_action_mask(99) == 0 && touchpad_action_mask(-1) == 0,
          "none and unknown give nothing");
    for (a = 1; a < TOUCHPAD_ACT_COUNT; a++) {
        check((all & touchpad_action_mask(a)) == 0 && touchpad_action_mask(a) != 0, "each action is its own button");
        all |= touchpad_action_mask(a);
    }
    if (fails) return 1;
    puts("touchpad_buttons_test: all passed");
    return 0;
}
