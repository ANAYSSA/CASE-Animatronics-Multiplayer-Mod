#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* All gameplay calls run on the Unity player thread. The lobby only uses the session handle. */
void case_game_tick(void *(*resolve)(const char *), const char *data_dir,
                    void (*on_menu)(void), void (*log_line)(const char *));
uint64_t case_game_session(void);
void case_game_appearance(int index);
void case_game_respawn(void);
int case_game_can_skip_intro(void);
void case_game_skip_intro(void);
void case_game_retry_launch(void);
void case_game_pause_recover(void);
int case_game_has_checkpoint(void);
int case_game_station_attached(void);
int case_game_needs_respawn(void);
#ifdef __cplusplus
}
#endif
