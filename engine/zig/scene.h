// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig scene bookkeeping core (engine/zig/scene.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ SceneManager
// keeps reading/writing scene files, parsing/creating JSON and creating the
// real GameObjects and components; it delegates the pure bookkeeping (loaded
// scene registry, current/start scene, lookups, dirty flag and change counter)
// to these functions when BONES_ZIG_SCENE is defined.
//
// Handles are opaque uint32_t values with a generation. A handle returned for
// an unregistered scene is rejected by every function instead of resolving to
// the recycled slot. Handle 0 is always invalid and is also used as "no
// current/start scene".
//
// Text spans are (pointer, length) pairs and are not null terminated. Names are
// copied into a fixed internal pool (at most 255 bytes are kept).
//
// Nothing here is thread safe; the C++ shell calls it from the engine thread
// like the state it replaced.

#ifndef BONES_ZIG_SCENE_H
#define BONES_ZIG_SCENE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Register a loaded scene with its file id and name. Returns 0 when the table
   is full. */
uint32_t bz_scene_register(uint64_t id, const char* name, size_t name_len);

/* Unregister a scene, remove it from the order, bump the slot generation and
   clear the current/start scene when they point at it. */
void bz_scene_unregister(uint32_t handle);
bool bz_scene_is_valid(uint32_t handle);

/* Scene identity. bz_scene_get_id returns 0 for an invalid handle. */
uint64_t bz_scene_get_id(uint32_t handle);
bool bz_scene_set_id(uint32_t handle, uint64_t id);

/* Name access. bz_scene_get_name copies into out (truncated to out_len) and
   returns the full stored length, so the caller can detect truncation. */
size_t bz_scene_get_name(uint32_t handle, char* out, size_t out_len);
bool bz_scene_set_name(uint32_t handle, const char* name, size_t name_len);

/* Registry order: bz_scene_get_at returns the handle at a position of the
   registration order, or 0 when out of range. Lookups return the first match
   in that order, or 0. */
uint32_t bz_scene_count(void);
uint32_t bz_scene_get_at(uint32_t index);
uint32_t bz_scene_find_by_id(uint64_t id);
uint32_t bz_scene_find_by_name(const char* name, size_t name_len);

/* Current and start (next scene to load) scene. Passing 0 clears the entry;
   an invalid handle is rejected and leaves it unchanged. */
uint32_t bz_scene_get_current(void);
bool bz_scene_set_current(uint32_t handle);
bool bz_scene_is_current(uint32_t handle);
uint32_t bz_scene_get_start(void);
bool bz_scene_set_start(uint32_t handle);
bool bz_scene_is_start(uint32_t handle);

/* Editor dirty flag and scene-change counter. The C++ shell calls
   bz_scene_notify_changed right before triggering its Event<>. */
bool bz_scene_is_dirty(void);
void bz_scene_set_dirty(bool value);
uint64_t bz_scene_change_count(void);
void bz_scene_notify_changed(void);

/* Reset the process-wide state (engine startup and unit tests). */
void bz_scene_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_SCENE_H */
