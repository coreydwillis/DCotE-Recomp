#pragma once
#include <stddef.h>

// multiplayer.c: the multiplayer preview (mp_game.h). Off unless the launcher wrote Engine/multiplayer-session.txt.
int coc_mp_configure(void);   // after rt_game_dir is set: 1 on, 0 off
int coc_mp_active(void);
void coc_mp_frame(void);      // once a frame, on the game's thread
void coc_mp_level_file(const char *path);   // the game opened a file: a level's file says which level loads (#201)
