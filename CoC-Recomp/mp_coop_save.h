/* MIT License - Copyright (c) 2026 Corey Willis
 * Clean-room atomic co-op save store for DCotE multiplayer (slots 1 to 3).
 * Mirrors the header-validated, atomic write-temp-then-rename design of Brain Tumbler's coop_save_store.h. */
#ifndef DCOTE_MP_COOP_SAVE_H
#define DCOTE_MP_COOP_SAVE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define MP_COOP_SAVE_HEADER "DCOTECOOPSAVE1"
#define MP_COOP_SAVE_SLOTS 3
#define MP_COOP_MAX_PLAYERS 8
#define MP_COOP_MAX_FACTS 2048
#define MP_COOP_LEVEL_MAX 48
#define MP_COOP_NAME_MAX 64
#define MP_COOP_KEY_MAX 96

/* Fact types persisted in a co-op save (transient runtime types are excluded).
 * Values match mp_net.h: MP_W_LEVEL (10), MP_W_HURT (11), and MP_W_RAN (14) are transient runtime/coordination state. */
#define MP_COOP_FACT_LEVEL 10
#define MP_COOP_FACT_HURT  11
#define MP_COOP_FACT_RAN   14

typedef struct {
    int type;
    char key[MP_COOP_KEY_MAX];
    int32_t value;
} MpCoopFact;

typedef struct {
    int slot;                                           /* 1..3 */
    int64_t saved_at;                                   /* Unix epoch seconds */
    char level[MP_COOP_LEVEL_MAX];
    int difficulty;                                     /* 1..4 */
    int friendly_fire;                                  /* 0 or 1 */
    int coop_enemies;                                   /* 0 or 1 */
    int player_count;
    char players[MP_COOP_MAX_PLAYERS][MP_COOP_NAME_MAX];
    int fact_count;
    MpCoopFact facts[MP_COOP_MAX_FACTS];
} MpCoopSaveData;

static void mp_coop_copy_line(char *dst, size_t cap, const char *src)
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
        dst[i] = (c < 0x20 || c == 0x7F || c == '\t') ? ' ' : (char)c;
        i++;
    }
    dst[i] = 0;
}

static int mp_coop_valid_slot(int slot)
{
    return slot >= 1 && slot <= MP_COOP_SAVE_SLOTS;
}

static int mp_coop_fact_is_transient(int type)
{
    return type == MP_COOP_FACT_LEVEL || type == MP_COOP_FACT_HURT || type == MP_COOP_FACT_RAN;
}

static void mp_coop_save_init(MpCoopSaveData *data, int slot, const char *level)
{
    if (!data)
        return;
    memset(data, 0, sizeof(*data));
    data->slot = mp_coop_valid_slot(slot) ? slot : 1;
    data->difficulty = 2;
    mp_coop_copy_line(data->level, sizeof(data->level), (level && level[0]) ? level : "01_HOUSE");
}

static int mp_coop_save_add_player(MpCoopSaveData *data, const char *name)
{
    if (!data || !name || !name[0] || data->player_count >= MP_COOP_MAX_PLAYERS)
        return 0;
    mp_coop_copy_line(data->players[data->player_count], MP_COOP_NAME_MAX, name);
    data->player_count++;
    return 1;
}

/* Adds or updates a world fact, skipping transient runtime facts. Returns 1 if stored, 0 if skipped/full. */
static int mp_coop_save_set_fact(MpCoopSaveData *data, int type, const char *key, int32_t value)
{
    int i;
    char clean_key[MP_COOP_KEY_MAX];
    if (!data || !key || !key[0] || mp_coop_fact_is_transient(type))
        return 0;
    mp_coop_copy_line(clean_key, sizeof(clean_key), key);
    if (!clean_key[0])
        return 0;
    for (i = 0; i < data->fact_count; i++) {
        if (data->facts[i].type == type && strcmp(data->facts[i].key, clean_key) == 0) {
            data->facts[i].value = value;
            return 1;
        }
    }
    if (data->fact_count >= MP_COOP_MAX_FACTS)
        return 0;
    data->facts[data->fact_count].type = type;
    strcpy(data->facts[data->fact_count].key, clean_key);
    data->facts[data->fact_count].value = value;
    data->fact_count++;
    return 1;
}

static int mp_coop_slot_path(const char *dir, int slot, char *out, size_t out_cap)
{
    if (!dir || !dir[0] || !mp_coop_valid_slot(slot) || !out || out_cap == 0)
        return 0;
#ifdef _WIN32
    return snprintf(out, out_cap, "%s\\coop-slot%d.save", dir, slot) < (int)out_cap;
#else
    return snprintf(out, out_cap, "%s/coop-slot%d.save", dir, slot) < (int)out_cap;
#endif
}

static int mp_coop_atomic_replace(const char *tmp_path, const char *final_path)
{
#ifdef _WIN32
    if (MoveFileExA(tmp_path, final_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileA(tmp_path);
    return 0;
#else
    if (rename(tmp_path, final_path) == 0)
        return 1;
    remove(tmp_path);
    return 0;
#endif
}

static int mp_coop_save_write(const MpCoopSaveData *data, const char *path)
{
    char tmp_path[1024];
    FILE *f;
    int i;
    if (!data || !path || !path[0] || !mp_coop_valid_slot(data->slot))
        return 0;
    if (snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path) >= (int)sizeof(tmp_path))
        return 0;
    f = fopen(tmp_path, "wb");
    if (!f)
        return 0;
    fprintf(f, "%s\n", MP_COOP_SAVE_HEADER);
    fprintf(f, "slot=%d\n", data->slot);
    fprintf(f, "saved_at=%lld\n", (long long)data->saved_at);
    fprintf(f, "level=%s\n", data->level[0] ? data->level : "01_HOUSE");
    fprintf(f, "difficulty=%d\n", (data->difficulty >= 1 && data->difficulty <= 4) ? data->difficulty : 2);
    fprintf(f, "friendly_fire=%d\n", data->friendly_fire ? 1 : 0);
    fprintf(f, "coop_enemies=%d\n", data->coop_enemies ? 1 : 0);
    for (i = 0; i < data->player_count && i < MP_COOP_MAX_PLAYERS; i++) {
        if (data->players[i][0])
            fprintf(f, "player=%s\n", data->players[i]);
    }
    for (i = 0; i < data->fact_count && i < MP_COOP_MAX_FACTS; i++) {
        const MpCoopFact *fact = &data->facts[i];
        if (!mp_coop_fact_is_transient(fact->type) && fact->key[0])
            fprintf(f, "fact=%d\t%d\t%s\n", fact->type, (int)fact->value, fact->key);
    }
    {
        int write_err = ferror(f);
        int close_err = fclose(f);
        if (write_err || close_err != 0) {
            remove(tmp_path);
            return 0;
        }
    }
    return mp_coop_atomic_replace(tmp_path, path);
}

static int mp_coop_save_load(MpCoopSaveData *data, const char *path)
{
    FILE *f;
    char line[256];
    MpCoopSaveData *tmp;
    int saw_header = 0;
    int read_err;
    if (!data || !path || !path[0])
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    tmp = (MpCoopSaveData *)calloc(1, sizeof(*tmp));
    if (!tmp) {
        fclose(f);
        return 0;
    }
    tmp->difficulty = 2;
    while (fgets(line, (int)sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = 0;
        if (!saw_header) {
            if (strcmp(line, MP_COOP_SAVE_HEADER) != 0) {
                free(tmp);
                fclose(f);
                return 0;
            }
            saw_header = 1;
            continue;
        }
        if (len == 0)
            continue;
        if (strncmp(line, "slot=", 5) == 0) {
            tmp->slot = atoi(line + 5);
        } else if (strncmp(line, "saved_at=", 9) == 0) {
            tmp->saved_at = (int64_t)strtoll(line + 9, NULL, 10);
        } else if (strncmp(line, "level=", 6) == 0) {
            mp_coop_copy_line(tmp->level, sizeof(tmp->level), line + 6);
        } else if (strncmp(line, "difficulty=", 11) == 0) {
            int d = atoi(line + 11);
            tmp->difficulty = (d >= 1 && d <= 4) ? d : 2;
        } else if (strncmp(line, "friendly_fire=", 14) == 0) {
            tmp->friendly_fire = atoi(line + 14) == 1;
        } else if (strncmp(line, "coop_enemies=", 13) == 0) {
            tmp->coop_enemies = atoi(line + 13) == 1;
        } else if (strncmp(line, "player=", 7) == 0) {
            mp_coop_save_add_player(tmp, line + 7);
        } else if (strncmp(line, "fact=", 5) == 0) {
            char *t1 = strchr(line + 5, '\t');
            char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
            if (!t1 || !t2) {
                free(tmp);
                fclose(f);
                return 0;
            }
            {
                char *end1 = NULL, *end2 = NULL;
                long ftype, fval;
                *t1 = 0;
                *t2 = 0;
                ftype = strtol(line + 5, &end1, 10);
                fval = strtol(t1 + 1, &end2, 10);
                if (end1 == line + 5 || *end1 != 0 || end2 == t1 + 1 || *end2 != 0 || t2[1] == 0) {
                    free(tmp);
                    fclose(f);
                    return 0;
                }
                if (!mp_coop_fact_is_transient((int)ftype)) {
                    if (!mp_coop_save_set_fact(tmp, (int)ftype, t2 + 1, (int32_t)fval)) {
                        free(tmp);
                        fclose(f);
                        return 0;
                    }
                }
            }
        }
    }
    read_err = ferror(f);
    fclose(f);
    if (read_err || !saw_header || !mp_coop_valid_slot(tmp->slot) || tmp->level[0] == 0) {
        free(tmp);
        return 0;
    }
    *data = *tmp;
    free(tmp);
    return 1;
}

#endif /* DCOTE_MP_COOP_SAVE_H */
