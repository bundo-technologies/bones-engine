// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig GameObject hierarchy core (engine/zig/game_object.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ GameObject keeps
// owning the std::shared_ptr / std::weak_ptr lifetime and delegates the
// hierarchy bookkeeping (name, parent, ordered children, active flag) to these
// functions when BONES_ZIG_GO is defined.
//
// Handles are opaque uint32_t values with a generation. A handle returned for a
// destroyed object is rejected by every function instead of resolving to the
// recycled slot. Handle 0 is always invalid and is also used as "no parent".

#ifndef BONES_ZIG_GAME_OBJECT_H
#define BONES_ZIG_GAME_OBJECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Create an object. The name is copied into a fixed internal pool (at most 127
   bytes are kept). Returns 0 when the table is full. */
uint32_t bz_go_create(const char* name, size_t name_len);

/* Destroy an object: detach it from its parent, orphan its children and bump
   the slot generation. Stale handles become invalid. */
void bz_go_destroy(uint32_t handle);

bool bz_go_is_valid(uint32_t handle);

/* Name access. bz_go_get_name copies into out (truncated to out_len) and
   returns the full stored length, so the caller can detect truncation. */
bool bz_go_set_name(uint32_t handle, const char* name, size_t name_len);
size_t bz_go_get_name(uint32_t handle, char* out, size_t out_len);

/* Hierarchy. bz_go_add_child appends the child (moving it to the end when it
   already is a child), rejects self-parenting and cycles, and returns false
   when nothing changed. */
uint32_t bz_go_get_parent(uint32_t handle);
bool bz_go_add_child(uint32_t parent, uint32_t child);
bool bz_go_remove_child(uint32_t parent, uint32_t child);
bool bz_go_detach(uint32_t handle);
uint32_t bz_go_get_child_count(uint32_t handle);
uint32_t bz_go_get_child(uint32_t handle, uint32_t index);
bool bz_go_is_parent_of(uint32_t ancestor, uint32_t descendant);

/* Active flag (the C++ side still computes local active from the parent chain). */
bool bz_go_set_active(uint32_t handle, bool active);
bool bz_go_get_active(uint32_t handle);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_GAME_OBJECT_H */
