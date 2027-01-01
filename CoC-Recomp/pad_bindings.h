/* MIT License - Copyright (c) 2026 Corey Willis
 * Controller button bindings: each button on the pad is set to one game action. The defaults are the layout shown in
 * the launcher's controller diagram. Portable C with no Windows calls, so tests/pad_bindings_test.c can run anywhere. */
#pragma once

/* The buttons that can be rebound, in the order of [Pad] BindA ... BindRight. The triggers, L3 and Start keep their
 * jobs (fire, aim, lean or sneak, pause). */
enum { PAD_BTN_A = 0, PAD_BTN_B, PAD_BTN_X, PAD_BTN_Y, PAD_BTN_LB, PAD_BTN_RB, PAD_BTN_R3, PAD_BTN_BACK,
       PAD_BTN_DUP, PAD_BTN_DDOWN, PAD_BTN_DLEFT, PAD_BTN_DRIGHT, PAD_BTN_COUNT };

/* What a button can do. The numbers are what the launcher writes to the ini file. */
enum { PAD_ACT_NONE = 0, PAD_ACT_USE, PAD_ACT_CROUCH, PAD_ACT_RELOAD, PAD_ACT_JUMP, PAD_ACT_HEAL, PAD_ACT_INVENTORY,
       PAD_ACT_SNEAK, PAD_ACT_SKIP, PAD_ACT_WEAPON, PAD_ACT_LEAN_LEFT, PAD_ACT_LEAN_RIGHT, PAD_ACT_NEXT_SLOT,
       PAD_ACT_COUNT };

/* The XInput bit (XINPUT_GAMEPAD_*) of each rebindable button. */
static inline unsigned pad_button_mask(int button)
{
    static const unsigned mask[PAD_BTN_COUNT] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200, 0x0080, 0x0020,
                                                  0x0001, 0x0002, 0x0004, 0x0008 };
    return button >= 0 && button < PAD_BTN_COUNT ? mask[button] : 0;
}

/* The default layout. */
static inline int pad_default_action(int button)
{
    static const int act[PAD_BTN_COUNT] = { PAD_ACT_USE, PAD_ACT_CROUCH, PAD_ACT_RELOAD, PAD_ACT_JUMP, PAD_ACT_HEAL,
                                            PAD_ACT_NEXT_SLOT, PAD_ACT_SNEAK, PAD_ACT_INVENTORY, PAD_ACT_SKIP,
                                            PAD_ACT_WEAPON, PAD_ACT_LEAN_LEFT, PAD_ACT_LEAN_RIGHT };
    return button >= 0 && button < PAD_BTN_COUNT ? act[button] : PAD_ACT_NONE;
}

static inline void pad_bindings_default(int *bind)
{
    for (int i = 0; i < PAD_BTN_COUNT; i++)
        bind[i] = pad_default_action(i);
}

/* A number from the ini file, or the default when it is out of range. */
static inline int pad_bindings_clean(int button, int value)
{
    return value >= 0 && value < PAD_ACT_COUNT ? value : pad_default_action(button);
}

/* The buttons among held that are set to the action. */
static inline unsigned pad_action_buttons(const int *bind, int action, unsigned held)
{
    unsigned out = 0;
    for (int i = 0; i < PAD_BTN_COUNT; i++)
        if (bind[i] == action)
            out |= pad_button_mask(i) & held;
    return out;
}

/* True when every button has its default action. */
static inline int pad_bindings_are_default(const int *bind)
{
    for (int i = 0; i < PAD_BTN_COUNT; i++)
        if (bind[i] != pad_default_action(i))
            return 0;
    return 1;
}
