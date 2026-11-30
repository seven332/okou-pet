#pragma once

#include <stdbool.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    AVATAR_RANDOM = -1,
    AVATAR_MOOD_COUNT = 23,
    VOICE_FEED = AVATAR_MOOD_COUNT,
    VOICE_GAME,
    VOICE_TOILET,
    VOICE_SLEEP,
    VOICE_NONE
};
void avatar_voice_start(i2c_master_bus_handle_t bus, void (*on_command)(int));
void avatar_voice_set_enabled(bool active);

#ifdef __cplusplus
}
#endif
