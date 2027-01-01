/* MIT License - Copyright (c) 2026 Corey Willis
 * Clean-room structured in-game overlay state for DCotE multiplayer.
 * Replaces single-line ops.notice with HUD lines, event feed, roster, and quick menu state. */
#ifndef DCOTE_MP_OVERLAY_H
#define DCOTE_MP_OVERLAY_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MP_OVL_HUD_LINES 3
#define MP_OVL_FEED_MAX 6
#define MP_OVL_LINE_MAX 128
#define MP_OVL_ROSTER_MAX 8
#define MP_OVL_FEED_MS 6000u
#define MP_OVL_MENU_MAX 12

typedef struct {
    char text[MP_OVL_LINE_MAX];
    uint32_t expires_at;
    int kind; /* 0=info, 1=join/leave, 2=item/event, 3=warning */
} MpOverlayFeedItem;

typedef struct {
    int slot;
    char name[32];
    char level[32];
    int team;
    int score;
    int ping_ms;
    int alive;
} MpOverlayRosterEntry;

typedef enum {
    MP_OVL_ACT_NONE = 0,
    MP_OVL_ACT_TELEPORT,
    MP_OVL_ACT_LEAVE,
    MP_OVL_ACT_SAVE_COOP,
    MP_OVL_ACT_DIFFICULTY,
    MP_OVL_ACT_FRIENDLY_FIRE,
    MP_OVL_ACT_COOP_ENEMIES,
    MP_OVL_ACT_START_ROUND,
    MP_OVL_ACT_STOP_ROUND
} MpOverlayAction;

typedef struct {
    char label[48];
    MpOverlayAction action;
    int host_only;
} MpOverlayMenuItem;

typedef struct {
    char hud[MP_OVL_HUD_LINES][MP_OVL_LINE_MAX];
    MpOverlayFeedItem feed[MP_OVL_FEED_MAX];
    int feed_count;
    MpOverlayRosterEntry roster[MP_OVL_ROSTER_MAX];
    int roster_count;
    int show_roster;
    int show_menu;
    int menu_selected;
    int leave_confirm;
    MpOverlayMenuItem menu[MP_OVL_MENU_MAX];
    int menu_count;
} MpOverlayState;

static void mp_ovl_copy(char *dst, size_t cap, const char *src)
{
    size_t i = 0;
    if (!dst || cap == 0)
        return;
    if (!src) {
        dst[0] = 0;
        return;
    }
    while (src[i] && i + 1 < cap) {
        unsigned char c = (unsigned char)src[i];
        dst[i] = (c < 0x20 || c == 0x7F) ? ' ' : (char)c;
        i++;
    }
    dst[i] = 0;
}

static void mp_ovl_init(MpOverlayState *ovl)
{
    if (!ovl)
        return;
    memset(ovl, 0, sizeof(*ovl));
}

static void mp_ovl_set_hud(MpOverlayState *ovl, int line_idx, const char *text)
{
    if (!ovl || line_idx < 0 || line_idx >= MP_OVL_HUD_LINES)
        return;
    mp_ovl_copy(ovl->hud[line_idx], MP_OVL_LINE_MAX, text);
}

static void mp_ovl_push_feed(MpOverlayState *ovl, const char *text, int kind, uint32_t now, uint32_t ttl_ms)
{
    if (!ovl || !text || !text[0])
        return;
    if (ttl_ms == 0)
        ttl_ms = MP_OVL_FEED_MS;
    if (ovl->feed_count >= MP_OVL_FEED_MAX) {
        memmove(&ovl->feed[0], &ovl->feed[1],
                (size_t)(MP_OVL_FEED_MAX - 1) * sizeof(MpOverlayFeedItem));
        ovl->feed_count = MP_OVL_FEED_MAX - 1;
    }
    mp_ovl_copy(ovl->feed[ovl->feed_count].text, MP_OVL_LINE_MAX, text);
    ovl->feed[ovl->feed_count].expires_at = now + ttl_ms;
    ovl->feed[ovl->feed_count].kind = kind;
    ovl->feed_count++;
}

static int mp_ovl_prune_feed(MpOverlayState *ovl, uint32_t now)
{
    int i, removed = 0;
    if (!ovl)
        return 0;
    for (i = 0; i < ovl->feed_count; ) {
        if ((int32_t)(now - ovl->feed[i].expires_at) >= 0) {
            memmove(&ovl->feed[i], &ovl->feed[i + 1],
                    (size_t)(ovl->feed_count - i - 1) * sizeof(MpOverlayFeedItem));
            ovl->feed_count--;
            removed++;
        } else {
            i++;
        }
    }
    return removed;
}

static void mp_ovl_build_menu(MpOverlayState *ovl, int is_host)
{
    int n = 0;
    if (!ovl)
        return;
    memset(ovl->menu, 0, sizeof(ovl->menu));
    mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Teleport to Player");
    ovl->menu[n++].action = MP_OVL_ACT_TELEPORT;
    mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Leave Session (press twice)");
    ovl->menu[n++].action = MP_OVL_ACT_LEAVE;
    if (is_host) {
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Save Co-op World");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_SAVE_COOP;
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Cycle Difficulty");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_DIFFICULTY;
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Toggle Friendly Fire");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_FRIENDLY_FIRE;
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Toggle Twice the Enemies");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_COOP_ENEMIES;
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Start Round");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_START_ROUND;
        mp_ovl_copy(ovl->menu[n].label, sizeof(ovl->menu[n].label), "Stop Round");
        ovl->menu[n].host_only = 1;
        ovl->menu[n++].action = MP_OVL_ACT_STOP_ROUND;
    }
    ovl->menu_count = n;
    if (ovl->menu_selected >= n)
        ovl->menu_selected = 0;
    ovl->leave_confirm = 0;
}

static void mp_ovl_menu_move(MpOverlayState *ovl, int delta)
{
    int idx;
    if (!ovl || ovl->menu_count <= 0)
        return;
    idx = (ovl->menu_selected + delta) % ovl->menu_count;
    if (idx < 0)
        idx += ovl->menu_count;
    if (idx != ovl->menu_selected)
        ovl->leave_confirm = 0;
    ovl->menu_selected = idx;
}

/* Returns MP_OVL_ACT_NONE on the first press of Leave (arming leave_confirm),
 * and MP_OVL_ACT_LEAVE on the second consecutive press. */
static MpOverlayAction mp_ovl_menu_confirm(MpOverlayState *ovl)
{
    MpOverlayAction act;
    if (!ovl || !ovl->show_menu || ovl->menu_selected < 0 || ovl->menu_selected >= ovl->menu_count)
        return MP_OVL_ACT_NONE;
    act = ovl->menu[ovl->menu_selected].action;
    if (act == MP_OVL_ACT_LEAVE) {
        if (!ovl->leave_confirm) {
            ovl->leave_confirm = 1;
            return MP_OVL_ACT_NONE;
        }
        ovl->leave_confirm = 0;
    }
    return act;
}

#endif /* DCOTE_MP_OVERLAY_H */
