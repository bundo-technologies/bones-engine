// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig gameplay bookkeeping core (engine/zig/gameplay.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ GameplayManager
// and ComponentManager keep owning the std::shared_ptr lifetime and still call
// Awake/Start/Update on the components, while the Zig side owns the pure
// bookkeeping: ordered component lists, enabled/awake/started flags, FIFO
// destruction queues, the game state and the live counters.
//
// Handles are opaque uint32_t values with a generation. A handle returned for a
// destroyed slot is rejected by every function instead of resolving to the
// recycled slot. Handle 0 is always invalid and is also used as "no object".
//
// type_id is the C++ typeid hash, kept opaque here so the Zig side never needs
// to know about C++ types.

#ifndef BONES_ZIG_GAMEPLAY_H
#define BONES_ZIG_GAMEPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Same values as the C++ GameState enum. */
typedef enum BzGameState
{
	BZ_GAME_STATE_STOPPED = 0,
	BZ_GAME_STATE_PAUSED = 1,
	BZ_GAME_STATE_STARTING = 2,
	BZ_GAME_STATE_PLAYING = 3
} BzGameState;

/* Reset every table, queue and the game state (back to Stopped). */
void bz_gp_reset(void);

/* Game state. */
void bz_gp_set_game_state(BzGameState state);
BzGameState bz_gp_get_game_state(void);

/* Objects. Destroying an object detaches its components but keeps them alive
   (the C++ side still owns them through shared_ptr). */
uint32_t bz_gp_object_create(void);
void bz_gp_object_destroy(uint32_t object);
bool bz_gp_object_is_valid(uint32_t object);
uint32_t bz_gp_object_count(void);

/* Ordered component list of an object. bz_gp_object_add_component appends the
   component, moving it to the end when it is already in that object. */
uint32_t bz_gp_object_component_count(uint32_t object);
uint32_t bz_gp_object_component_at(uint32_t object, uint32_t index);
bool bz_gp_object_add_component(uint32_t object, uint32_t component);
bool bz_gp_object_remove_component(uint32_t object, uint32_t component);

/* Components. object may be 0 (unattached) and type_id may be 0 (untyped). */
uint32_t bz_gp_component_create(uint32_t object, uint64_t type_id);
void bz_gp_component_destroy(uint32_t component);
bool bz_gp_component_is_valid(uint32_t component);
uint32_t bz_gp_component_count(void);
uint32_t bz_gp_component_object(uint32_t component);
uint64_t bz_gp_component_type(uint32_t component);

/* Per-component flags. Setters return false for an invalid handle, getters
   return false for an invalid handle. */
bool bz_gp_component_set_enabled(uint32_t component, bool enabled);
bool bz_gp_component_get_enabled(uint32_t component);
bool bz_gp_component_set_awake(uint32_t component, bool awake);
bool bz_gp_component_get_awake(uint32_t component);
bool bz_gp_component_set_started(uint32_t component, bool started);
bool bz_gp_component_get_started(uint32_t component);

/* Components ordered by type, in creation order. */
uint32_t bz_gp_component_count_for_type(uint64_t type_id);
uint32_t bz_gp_component_at_type(uint64_t type_id, uint32_t index);

/* FIFO destruction queues. Push rejects handle 0 and a full queue; pop returns
   0 when the queue is empty. */
bool bz_gp_object_destroy_queue_push(uint32_t object);
uint32_t bz_gp_object_destroy_queue_pop(void);
uint32_t bz_gp_object_destroy_queue_count(void);
void bz_gp_object_destroy_queue_clear(void);

bool bz_gp_component_destroy_queue_push(uint32_t component);
uint32_t bz_gp_component_destroy_queue_pop(void);
uint32_t bz_gp_component_destroy_queue_count(void);
void bz_gp_component_destroy_queue_clear(void);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_GAMEPLAY_H */
