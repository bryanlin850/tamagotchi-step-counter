// cat_rig_data.h
// The cat rig built into the firmware (cat_rig_data.c, written by standalone/tools/make_rig_data.py).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
extern const size_t cat_rig_len;
extern const uint8_t cat_rig[];
#ifdef __cplusplus
}
#endif
