// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig pathfinding core (engine/zig/pathfinding.zig).
//
// No allocation crosses this ABI: every buffer is owned by the caller.
// Tile references are indices into the tile array (x * y_size + y) or -1.

#ifndef BONES_ZIG_PATHFINDING_H
#define BONES_ZIG_PATHFINDING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BzAstarTile
{
	int32_t previous; /* tile index or -1 */
	int32_t g;
	int32_t h;
	int32_t f;
	int32_t x;
	int32_t y;
	bool closed;
	bool is_obstacle;
	bool in_list;
} BzAstarTile;

typedef struct BzAstar
{
	BzAstarTile* grid; /* x_size * y_size tiles */
	int32_t* open;     /* open list, capacity >= x_size * y_size */
	int32_t open_count;
	int32_t open_capacity;
	int32_t x_size;
	int32_t y_size;
	float start_x;
	float start_y;
	float end_x;
	float end_y;
	int32_t current;  /* tile index or -1 */
	int32_t end_tile; /* tile index or -1 */
	bool cant_access;
	bool low_accuracy;
	bool can_pass_corners;
} BzAstar;

typedef struct BzDijkstras
{
	int32_t* dist;
	int32_t* path;
	int32_t* used_path;
	int32_t** nodes; /* square_size x square_size adjacency matrix, 0 = no edge */
	int32_t square_size;
	int32_t path_count;
	bool* explored; /* square_size scratch values */
} BzDijkstras;

/* A* ------------------------------------------------------------------- */

/* Initializes the state on caller memory and resets the grid. The destination
   (start/end) is kept, so a resize does not move it, like the C++ class. */
void bz_astar_init(BzAstar* state, BzAstarTile* grid, int32_t* open, int32_t open_capacity, int32_t x_size, int32_t y_size);
void bz_astar_reset(BzAstar* state, bool clear_obstacles);
void bz_astar_set_obstacle(BzAstar* state, int32_t x, int32_t y, bool is_obstacle);
/* Returns false (and keeps the old destination) when a position is outside the grid. */
bool bz_astar_set_destination(BzAstar* state, float start_x, float start_y, float end_x, float end_y);
/* Returns the path length (0 when there is no path). Writes the tile indices,
   start first, up to out_capacity entries; out may be NULL to only measure. */
int32_t bz_astar_get_path(BzAstar* state, int32_t* out, int32_t out_capacity);

/* Dijkstra ------------------------------------------------------------- */

int32_t bz_dijkstras_get_min(const int32_t* dist, const bool* visited, int32_t size);
void bz_dijkstras_fill_path(const int32_t* parent, int32_t* path, int32_t i, int32_t path_index);
/* Returns the required length and writes at most out_len bytes of the
   "i " sequence (same output as the C++ std::string version). */
size_t bz_dijkstras_print_parent_path(const int32_t* parent, int32_t i, char* out, size_t out_len);
void bz_dijkstras_process(BzDijkstras* state, int32_t source, int32_t destination);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_PATHFINDING_H */
