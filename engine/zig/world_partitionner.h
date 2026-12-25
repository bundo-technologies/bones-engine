// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig world-partition core (engine/zig/world_partitionner.zig).
//
// The geometry helpers are pure. The spatial index is a generic
// (x, y, z) -> uint64 table on caller-provided entries; the C++ side stores its
// Chunk pointers as payloads. Payload 0 means "not found".

#ifndef BONES_ZIG_WORLD_PARTITIONNER_H
#define BONES_ZIG_WORLD_PARTITIONNER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BZ_VEC3_DEFINED
#define BZ_VEC3_DEFINED
typedef struct BzVec3
{
	float x;
	float y;
	float z;
} BzVec3;
#endif

enum
{
	BZ_WP_ENTRY_EMPTY = 0,
	BZ_WP_ENTRY_USED = 1,
	BZ_WP_ENTRY_TOMBSTONE = 2,
};

typedef struct BzWpEntry
{
	int32_t x;
	int32_t y;
	int32_t z;
	uint32_t state;
	uint64_t payload;
} BzWpEntry;

typedef struct BzWpTree
{
	BzWpEntry* entries;
	uint32_t capacity;
	uint32_t count;
	uint32_t tombstones;
} BzWpTree;

/* Geometry ------------------------------------------------------------- */

bool bz_wp_cube_intersects_sphere(BzVec3 cube_min, int32_t cube_size, BzVec3 sphere_center, float sphere_radius);
/* Returns the number of cubes touched by the sphere and writes up to
   out_capacity min corners to out (out may be NULL to only count). */
uint32_t bz_wp_cubes_intersected_by_sphere(BzVec3 pos, float r, int32_t cube_size, BzVec3* out, uint32_t out_capacity);

/* Spatial index -------------------------------------------------------- */

void bz_wp_tree_init(BzWpTree* tree, BzWpEntry* entries, uint32_t capacity);
void bz_wp_tree_clear(BzWpTree* tree);
/* Returns false when the table is full. Replaces an existing key. */
bool bz_wp_tree_insert(BzWpTree* tree, int32_t x, int32_t y, int32_t z, uint64_t payload);
uint64_t bz_wp_tree_get(const BzWpTree* tree, int32_t x, int32_t y, int32_t z);
bool bz_wp_tree_remove(BzWpTree* tree, int32_t x, int32_t y, int32_t z);
uint32_t bz_wp_tree_count(const BzWpTree* tree);
/* Reads the used entry at slot index (0..capacity) for iteration. */
bool bz_wp_tree_entry_at(const BzWpTree* tree, uint32_t index, int32_t* x, int32_t* y, int32_t* z, uint64_t* payload);
/* Returns the payloads of the chunks touched by the sphere. */
uint32_t bz_wp_tree_query_sphere(const BzWpTree* tree, BzVec3 pos, float r, int32_t cube_size, uint64_t* out, uint32_t out_capacity);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_WORLD_PARTITIONNER_H */
