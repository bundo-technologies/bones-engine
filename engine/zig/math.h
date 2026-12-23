// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig math core (engine/zig/math.zig).
//
// The structs mirror the C++ math classes field by field (same order, same
// float type), so a BonesVec3 can be passed where a Vector3 is expected once
// the C++ class is replaced by a typedef. BonesMat4 is column-major like
// glm::mat4: m[column * 4 + row].

#ifndef BONES_ZIG_MATH_H
#define BONES_ZIG_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

#define BONES_PI 3.14159265359f

typedef struct BonesVec2 {
	float x;
	float y;
} BonesVec2;

typedef struct BonesVec2Int {
	int x;
	int y;
} BonesVec2Int;

typedef struct BonesVec3 {
	float x;
	float y;
	float z;
} BonesVec3;

typedef struct BonesVec4 {
	float x;
	float y;
	float z;
	float w;
} BonesVec4;

// Same layout as Quaternion: x, y, z, w (w is the scalar part).
typedef struct BonesQuat {
	float x;
	float y;
	float z;
	float w;
} BonesQuat;

// Column-major 4x4 matrix, same memory layout as glm::mat4.
typedef struct BonesMat4 {
	float m[16];
} BonesMat4;

// ---------------------------------------------------------------- Math

// Same as Math::Lerp (does not clamp t).
float bones_math_lerp(float a, float b, float t);

// Same as Math::Clamp.
float bones_math_clamp(float value, float min, float max);

// ---------------------------------------------------------------- Vector2

BonesVec2 bones_vec2_make(float x, float y);
BonesVec2 bones_vec2_add(BonesVec2 a, BonesVec2 b);
BonesVec2 bones_vec2_sub(BonesVec2 a, BonesVec2 b);
BonesVec2 bones_vec2_neg(BonesVec2 a);
BonesVec2 bones_vec2_mul(BonesVec2 a, BonesVec2 b);
BonesVec2 bones_vec2_mul_scalar(BonesVec2 a, float s);
BonesVec2 bones_vec2_div(BonesVec2 a, BonesVec2 b);
BonesVec2 bones_vec2_div_scalar(BonesVec2 a, float s);
float bones_vec2_dot(BonesVec2 a, BonesVec2 b);
float bones_vec2_magnitude(BonesVec2 a);
float bones_vec2_squared_magnitude(BonesVec2 a);
// A zero vector normalizes to zero, like Vector2::Normalized.
BonesVec2 bones_vec2_normalized(BonesVec2 a);
float bones_vec2_distance(BonesVec2 a, BonesVec2 b);
BonesVec2 bones_vec2_lerp(BonesVec2 a, BonesVec2 b, float t);
float bones_vec2_min(BonesVec2 a);
float bones_vec2_max(BonesVec2 a);

// ------------------------------------------------------------- Vector2Int

BonesVec2Int bones_vec2_int_make(int x, int y);
BonesVec2Int bones_vec2_int_add(BonesVec2Int a, BonesVec2Int b);
BonesVec2Int bones_vec2_int_sub(BonesVec2Int a, BonesVec2Int b);
BonesVec2Int bones_vec2_int_neg(BonesVec2Int a);
BonesVec2Int bones_vec2_int_mul_scalar(BonesVec2Int a, float s);
BonesVec2Int bones_vec2_int_div_scalar(BonesVec2Int a, float s);
float bones_vec2_int_magnitude(BonesVec2Int a);
float bones_vec2_int_squared_magnitude(BonesVec2Int a);
float bones_vec2_int_distance(BonesVec2Int a, BonesVec2Int b);
int bones_vec2_int_min(BonesVec2Int a);
int bones_vec2_int_max(BonesVec2Int a);

// ---------------------------------------------------------------- Vector3

BonesVec3 bones_vec3_make(float x, float y, float z);
BonesVec3 bones_vec3_add(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_sub(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_neg(BonesVec3 a);
BonesVec3 bones_vec3_mul(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_mul_scalar(BonesVec3 a, float s);
BonesVec3 bones_vec3_div(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_div_scalar(BonesVec3 a, float s);
float bones_vec3_dot(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_cross(BonesVec3 a, BonesVec3 b);
float bones_vec3_magnitude(BonesVec3 a);
float bones_vec3_squared_magnitude(BonesVec3 a);
// A zero vector normalizes to zero, like Vector3::Normalized.
BonesVec3 bones_vec3_normalized(BonesVec3 a);
float bones_vec3_distance(BonesVec3 a, BonesVec3 b);
BonesVec3 bones_vec3_lerp(BonesVec3 a, BonesVec3 b, float t);
// Same as Vector3::LookAt: pitch/yaw in degrees, z is always 0.
BonesVec3 bones_vec3_look_at(BonesVec3 from, BonesVec3 to);
float bones_vec3_min(BonesVec3 a);
float bones_vec3_max(BonesVec3 a);

// ---------------------------------------------------------------- Vector4

BonesVec4 bones_vec4_make(float x, float y, float z, float w);
BonesVec4 bones_vec4_add(BonesVec4 a, BonesVec4 b);
BonesVec4 bones_vec4_sub(BonesVec4 a, BonesVec4 b);
BonesVec4 bones_vec4_neg(BonesVec4 a);
BonesVec4 bones_vec4_mul(BonesVec4 a, BonesVec4 b);
BonesVec4 bones_vec4_mul_scalar(BonesVec4 a, float s);
BonesVec4 bones_vec4_div(BonesVec4 a, BonesVec4 b);
BonesVec4 bones_vec4_div_scalar(BonesVec4 a, float s);
float bones_vec4_dot(BonesVec4 a, BonesVec4 b);
float bones_vec4_magnitude(BonesVec4 a);
float bones_vec4_squared_magnitude(BonesVec4 a);
// A zero vector normalizes to zero, like Vector4::Normalized.
BonesVec4 bones_vec4_normalized(BonesVec4 a);
BonesVec4 bones_vec4_lerp(BonesVec4 a, BonesVec4 b, float t);
float bones_vec4_min(BonesVec4 a);
float bones_vec4_max(BonesVec4 a);

// ------------------------------------------------------------- Quaternion
//
// Quaternion conventions are the C++ ones: x, y, z are the vector part, w the
// scalar part, and rotations follow the engine's Y-up right-handed layout.
// Like the C++ constructors, bones_quat_make, bones_quat_mul,
// bones_quat_lerp, bones_quat_angle_axis and bones_quat_inverse normalize
// their result; bones_quat_euler does not (it matches Quaternion::Euler).

BonesQuat bones_quat_make(float x, float y, float z, float w);
// Stores the components as-is, without normalizing (for ABI/data transfer).
BonesQuat bones_quat_raw(float x, float y, float z, float w);
BonesQuat bones_quat_identity(void);
BonesQuat bones_quat_normalize(BonesQuat q);
BonesQuat bones_quat_normalized(BonesQuat q);
float bones_quat_dot(BonesQuat a, BonesQuat b);
BonesQuat bones_quat_mul(BonesQuat a, BonesQuat b);
BonesQuat bones_quat_lerp(BonesQuat a, BonesQuat b, float t);
BonesQuat bones_quat_angle_axis(float angle_degrees, BonesVec3 axis);
BonesQuat bones_quat_euler(float x_degrees, float y_degrees, float z_degrees);
BonesVec3 bones_quat_to_euler(BonesQuat q);
BonesQuat bones_quat_inverse(BonesQuat q);
BonesVec3 bones_quat_forward(BonesQuat q);
BonesVec3 bones_quat_up(BonesQuat q);
BonesVec3 bones_quat_right(BonesQuat q);
// Same as operator*(const Quaternion&, const Vector3&).
BonesVec3 bones_quat_rotate_vec3(BonesQuat q, BonesVec3 v);

// ---------------------------------------------------------------- Matrix4
//
// GLM-compatible, right-handed, column-major. The un-suffixed projection
// helpers match GLM's default (right-handed, depth -1..1, as used by
// glm::perspective and glm::ortho); the _zo variants match the zero-to-one
// depth range used by glm::orthoZO (and Vulkan).

BonesMat4 bones_mat4_identity(void);
BonesMat4 bones_mat4_multiply(BonesMat4 a, BonesMat4 b);
BonesMat4 bones_mat4_transpose(BonesMat4 m);
BonesMat4 bones_mat4_inverse(BonesMat4 m);
BonesMat4 bones_mat4_translate(BonesMat4 m, BonesVec3 v);
BonesMat4 bones_mat4_scale(BonesMat4 m, BonesVec3 v);
BonesMat4 bones_mat4_rotate(BonesMat4 m, float angle_radians, BonesVec3 axis);
BonesMat4 bones_mat4_from_quat(BonesQuat q);
BonesQuat bones_mat4_to_quat(BonesMat4 m);
BonesMat4 bones_mat4_perspective(float fovy_radians, float aspect, float near, float far);
BonesMat4 bones_mat4_perspective_zo(float fovy_radians, float aspect, float near, float far);
BonesMat4 bones_mat4_ortho(float left, float right, float bottom, float top, float near, float far);
BonesMat4 bones_mat4_ortho_zo(float left, float right, float bottom, float top, float near, float far);
BonesMat4 bones_mat4_look_at(BonesVec3 eye, BonesVec3 center, BonesVec3 up);
// Applies m to (p, 1) without the perspective divide.
BonesVec3 bones_mat4_transform_point(BonesMat4 m, BonesVec3 p);
// Applies m to (v, 0).
BonesVec3 bones_mat4_transform_direction(BonesMat4 m, BonesVec3 v);

#ifdef __cplusplus
}
#endif

#endif // BONES_ZIG_MATH_H
