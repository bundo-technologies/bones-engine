// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig time core (engine/zig/time.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ Time and
// DateTime classes keep their public behaviour and delegate the state machine
// and the formatting to these functions when BONES_ZIG_TIME is defined.
//
// Time is a process-wide state machine. The C++ shell reads the monotonic
// clock and passes a nanosecond timestamp to bz_time_update; the Zig side
// applies the time scale, the 0.2 s per-frame clamp and the accumulators.

#ifndef BONES_ZIG_TIME_H
#define BONES_ZIG_TIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Same field order as the C++ DateTime class. */
typedef struct BzDateTime
{
	uint32_t second;
	uint32_t minute;
	uint32_t hour;
	uint32_t day;
	uint32_t month;
	uint32_t year;
} BzDateTime;

/* Time state machine. now_ns is a monotonic timestamp in nanoseconds. */
void bz_time_init(void);
void bz_time_reset(uint64_t now_ns);
void bz_time_update(uint64_t now_ns);
void bz_time_set_scale(float time_scale);
float bz_time_get_time(void);
float bz_time_get_unscaled_time(void);
float bz_time_get_delta_time(void);
float bz_time_get_unscaled_delta_time(void);
float bz_time_get_time_scale(void);

/* DateTime helpers. month and year use the tm convention (0-based month,
   years since 1900), exactly like localtime. */
BzDateTime bz_date_time_from_tm(uint32_t second, uint32_t minute, uint32_t hour, uint32_t month_day, uint32_t month, uint32_t year);
size_t bz_date_time_to_string(const BzDateTime* date_time, char* out, size_t out_len);
bool bz_date_time_parse(const char* text, size_t len, BzDateTime* out);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_TIME_H */
