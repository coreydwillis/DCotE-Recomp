/* MIT License - Copyright (c) 2026 Corey Willis
 * The DualShock 4 / DualSense touchpad as two buttons: pressing its left half and its right half are each set to a
 * controller button (Back/Share and Start/Options unless the player chose others).
 * Portable C with no Windows calls, so tests/touchpad_buttons_test.c can run it anywhere. */
#pragma once

#define TOUCHPAD_WIDTH 1920          /* the touchpad's x range is 0..1919 */
#define TOUCHPAD_MIDDLE_PERCENT 10   /* the middle tenth of the width does nothing, so a press near the seam can't be the wrong button */

enum { TOUCHPAD_NONE = 0, TOUCHPAD_LEFT = 1, TOUCHPAD_RIGHT = 2 };

typedef struct {
    int clicking; /* the pad's button was down at the last update */
    int side;     /* the side chosen when it went down, kept until it is let go */
} TouchpadButtons;

static inline void touchpad_buttons_reset(TouchpadButtons *t)
{
    t->clicking = 0;
    t->side = TOUCHPAD_NONE;
}

/* One report. click: the touchpad's button is down. active and x: a finger is on the pad, and where. Returns the side
 * that is held, or TOUCHPAD_NONE. A press picks its side by the finger's place when it goes down and keeps it until the
 * button is let go, so a finger that slides doesn't change the button. A press with no finger does nothing. */
static inline int touchpad_buttons_update(TouchpadButtons *t, int click, int active, int x)
{
    if (!click) {
        t->clicking = 0;
        t->side = TOUCHPAD_NONE;
        return TOUCHPAD_NONE;
    }
    if (!t->clicking) {
        int half = TOUCHPAD_WIDTH / 2, gap = TOUCHPAD_WIDTH * TOUCHPAD_MIDDLE_PERCENT / 200;
        t->clicking = 1;
        t->side = TOUCHPAD_NONE;
        if (active) {
            if (x < half - gap) t->side = TOUCHPAD_LEFT;
            else if (x > half + gap) t->side = TOUCHPAD_RIGHT;
        }
    }
    return t->side;
}

/* What a half can be set to. The numbers are the launcher's: [Pad] TouchpadLeft and TouchpadRight. */
enum { TOUCHPAD_ACT_NONE = 0, TOUCHPAD_ACT_BACK, TOUCHPAD_ACT_START, TOUCHPAD_ACT_A, TOUCHPAD_ACT_B, TOUCHPAD_ACT_X,
       TOUCHPAD_ACT_Y, TOUCHPAD_ACT_LB, TOUCHPAD_ACT_RB, TOUCHPAD_ACT_L3, TOUCHPAD_ACT_R3, TOUCHPAD_ACT_DUP,
       TOUCHPAD_ACT_DDOWN, TOUCHPAD_ACT_DLEFT, TOUCHPAD_ACT_DRIGHT, TOUCHPAD_ACT_COUNT };

/* The action's XInput button bits (XINPUT_GAMEPAD_*), 0 for none or an unknown number. */
static inline unsigned touchpad_action_mask(int action)
{
    static const unsigned mask[TOUCHPAD_ACT_COUNT] = { 0, 0x0020, 0x0010, 0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200,
                                                      0x0040, 0x0080, 0x0001, 0x0002, 0x0004, 0x0008 };
    return action > 0 && action < TOUCHPAD_ACT_COUNT ? mask[action] : 0;
}

/* The bits a held side gives, for the chosen actions. */
static inline unsigned touchpad_side_mask(int side, int left_action, int right_action)
{
    return side == TOUCHPAD_LEFT ? touchpad_action_mask(left_action) : side == TOUCHPAD_RIGHT ? touchpad_action_mask(right_action) : 0;
}
