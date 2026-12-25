// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig tools core (engine/zig/tools.zig).
//
// This header is plain C: no C++ types, no exceptions. The C++ utility classes
// (EndianUtils, StringUtils, Spline, FpsCounter, InternalMath) keep their
// public API and delegate the pure parts to these functions when
// BONES_ZIG_TOOLS is defined.

#ifndef BONES_ZIG_TOOLS_H
#define BONES_ZIG_TOOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BZ_VEC2_DEFINED
#define BZ_VEC2_DEFINED
typedef struct BzVec2
{
	float x;
	float y;
} BzVec2;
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

/* A non-owning view of a part of a string. */
typedef struct BzStringSpan
{
	const char* ptr;
	size_t len;
} BzStringSpan;

/* Endian helpers. */
bool bz_tools_is_big_endian(void);
void bz_tools_swap_endian(const void* src, void* dst, size_t size);

/* String helpers, mirroring StringUtils. */
void bz_tools_string_to_lower(char* buffer, size_t len);
void bz_tools_string_to_upper(char* buffer, size_t len);
/* Returns the total number of parts and writes up to out_cap spans into out
   (out may be NULL to only count). Empty parts are skipped. */
size_t bz_tools_string_split(const char* text, size_t text_len, char delimiter, BzStringSpan* out, size_t out_cap);
bool bz_tools_find_tag(const char* text, size_t text_len, size_t index, size_t text_size, const char* to_find, size_t to_find_len, size_t* start_position, size_t* end_position);

/* Cubic Bezier evaluation of one spline segment. */
BzVec3 bz_tools_curve_bezier(float p0x, float p0y, float p0z, float p1x, float p1y, float p1z, float p2x, float p2y, float p2z, float p3x, float p3y, float p3z, float t);

/* FPS counter helpers. bz_tools_fps_display returns 0 when the text is not due
   yet, otherwise the length of the shortened number written into out. */
void bz_tools_fps_accumulate(float* last_fps, float* update_counter, float delta_time);
size_t bz_tools_fps_display(float last_fps, float* update_counter, float delta_time, bool show_average, char* out, size_t out_len);

/* InternalMath helpers. */
void bz_tools_multiply_matrices(const float* a, const float* b, float* result, int rows_a, int cols_a, int rows_b, int cols_b);
unsigned int bz_tools_next_pow2(unsigned int value);
unsigned int bz_tools_previous_pow2(unsigned int value);
BzVec3 bz_tools_direction_3d(float angle_a, float angle_b);
BzVec2 bz_tools_direction_2d(float angle);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_TOOLS_H */
