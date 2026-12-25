// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig Transform core (engine/zig/transform.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ Transform keeps
// owning the GameObject hierarchy, the Event<> objects and the public glm
// getters, and stores the opaque handle returned here when BONES_ZIG_TRANSFORM
// is defined.
//
// Handles are opaque uint32_t values with a generation. A handle returned for a
// destroyed transform is rejected by every function instead of resolving to
// the recycled slot. Handle 0 is always invalid and is also used as "no
// parent".

#ifndef BONES_ZIG_TRANSFORM_H
#define BONES_ZIG_TRANSFORM_H

#include <stdbool.h>
#include <stdint.h>

#include "math.h"

#ifdef __cplusplus
extern "C" {
#endif

// Row-major 3x3 rotation matrix, same layout as the C++ rotationMatrix[9]
// member (column-major matrix flattened as column * 3 + row).
typedef struct BonesMat3 {
	float m[9];
} BonesMat3;

// Called after a matrix update. The C++ shell triggers the Transform's
// Event<> and refreshes its mirror fields here.
typedef void (*BonesTransformUpdateFn)(void* user);

/* Lifetime. Returns 0 when the table is full. */
uint32_t bz_transform_create(void);
void bz_transform_destroy(uint32_t handle);
bool bz_transform_is_valid(uint32_t handle);

/* Optional callback invoked after every matrix update (including the updates
   propagated to children). */
void bz_transform_set_update_callback(uint32_t handle, BonesTransformUpdateFn cb, void* user);

/* Hierarchy. bz_transform_set_parent appends the child (moving it to the end
   when it already is a child), rejects self-parenting and cycles, and returns
   false when nothing changed. Handle 0 means "no parent". */
uint32_t bz_transform_get_parent(uint32_t handle);
bool bz_transform_set_parent(uint32_t parent, uint32_t child);
bool bz_transform_detach(uint32_t handle);
uint32_t bz_transform_get_child_count(uint32_t handle);
uint32_t bz_transform_get_child(uint32_t handle, uint32_t index);

/* State access. All vec3/quat values use the engine conventions of the C++
   Vector3/Quaternion classes. */
BonesVec3 bz_transform_get_local_position(uint32_t handle);
BonesVec3 bz_transform_get_position(uint32_t handle);
BonesQuat bz_transform_get_local_rotation(uint32_t handle);
BonesQuat bz_transform_get_rotation(uint32_t handle);
BonesVec3 bz_transform_get_local_euler(uint32_t handle);
BonesVec3 bz_transform_get_euler(uint32_t handle);
BonesVec3 bz_transform_get_local_scale(uint32_t handle);
BonesVec3 bz_transform_get_scale(uint32_t handle);
BonesMat4 bz_transform_get_matrix(uint32_t handle);
BonesMat3 bz_transform_get_rotation_matrix(uint32_t handle);

void bz_transform_set_local_position(uint32_t handle, BonesVec3 value);
void bz_transform_set_position(uint32_t handle, BonesVec3 value);
void bz_transform_set_local_rotation(uint32_t handle, BonesQuat value);
void bz_transform_set_rotation(uint32_t handle, BonesQuat value);
void bz_transform_set_local_euler(uint32_t handle, BonesVec3 value);
void bz_transform_set_euler(uint32_t handle, BonesVec3 value);
void bz_transform_set_local_scale(uint32_t handle, BonesVec3 value);
void bz_transform_set_matrix(uint32_t handle, BonesMat4 matrix);

void bz_transform_set_dirty(uint32_t handle, bool dirty);
bool bz_transform_get_dirty(uint32_t handle);

/* Updates, mirroring the private C++ methods. bz_transform_update_world
   recomputes the world values and propagates to the children; the matrix
   update invokes the update callback when it actually rebuilds the matrix. */
void bz_transform_on_parent_changed(uint32_t handle);
void bz_transform_update_matrix(uint32_t handle);
void bz_transform_update_world(uint32_t handle);
void bz_transform_update_world_position(uint32_t handle);
void bz_transform_update_world_rotation(uint32_t handle);
void bz_transform_update_world_scale(uint32_t handle);
void bz_transform_set_children_world_positions(uint32_t handle);
void bz_transform_update_local_rotation(uint32_t handle);

/* Conversions kept for the legacy private helpers. */
BonesVec3 bz_transform_get_local_position_from_matrices(BonesMat4 child, BonesMat4 parent);
BonesVec3 bz_transform_get_local_rotation_from_world_rotations(BonesVec3 child_world, BonesVec3 parent_world);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_TRANSFORM_H */
