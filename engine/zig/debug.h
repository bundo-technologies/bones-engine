// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig debug core (engine/zig/debug.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ Debug and
// Performance classes keep their public behaviour and delegate the leaf work
// to these functions when BONES_ZIG_DEBUG is defined.
//
// Text spans are (pointer, length) pairs. They are NOT null terminated and may
// contain embedded NUL bytes. The caller owns every buffer: functions write
// into out and return how many bytes they produced.
//
// Nothing here is thread safe. The C++ shell serialises calls with its debug
// mutex, exactly like it did around s_debugMessageHistory.

#ifndef BONES_ZIG_DEBUG_H
#define BONES_ZIG_DEBUG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Log levels, matching the C++ DebugType and the public BonesLogLevel. */
typedef enum bz_debug_level
{
	BZ_DEBUG_LEVEL_LOG = 0,
	BZ_DEBUG_LEVEL_WARNING = 1,
	BZ_DEBUG_LEVEL_ERROR = 2
} bz_debug_level;

/* Maximum number of bytes stored per history message. */
#define BZ_DEBUG_MESSAGE_CAPACITY 512

/* Maximum number of history entries kept by the ring buffer. */
#define BZ_DEBUG_HISTORY_CAPACITY 256

/* Reset the process wide state (filter, history and counters). */
void bz_debug_init(void);

/* Level filter. Messages below the minimum level are dropped. */
void bz_debug_set_min_level(int level);
int bz_debug_min_level(void);
int bz_debug_should_log(int level);

/* Message formatting, matching Debug::Print / PrintWarning / PrintError.
   colored uses the legacy ANSI sequences. Returns the byte count, or 0 when
   out is too small or the level is invalid. */
size_t bz_debug_format_length(int level, size_t text_len, int colored);
size_t bz_debug_format(int level, const char *text, size_t text_len, int colored, char *out, size_t out_len);

/* Bounded history. Identical (level, message) pairs only increment count.
   bz_debug_history_get copies entry index (0 is the oldest) into out; it
   returns 1 when the entry exists. */
void bz_debug_history_add(int level, const char *message, size_t message_len);
void bz_debug_history_clear(void);
size_t bz_debug_history_count(void);
int bz_debug_history_get(size_t index, char *out, size_t out_len, size_t *out_written, int *level, uint32_t *count);

/* Log file sink. bz_debug_open_log_file creates or truncates the file and
   returns 1 on success. bz_debug_write_file returns the byte count or -1. */
int bz_debug_open_log_file(const char *path, size_t path_len);
int64_t bz_debug_write_file(const char *text, size_t text_len);
void bz_debug_close_log_file(void);

/* Simple performance counters (draw calls, triangles, material updates). */
void bz_debug_perf_add_draw_call(void);
void bz_debug_perf_add_draw_triangles(int count);
void bz_debug_perf_add_material_update(void);
int bz_debug_perf_draw_call_count(void);
int bz_debug_perf_draw_triangles_count(void);
int bz_debug_perf_updated_material_count(void);
void bz_debug_perf_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_DEBUG_H */
