// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Flat C ABI of the Zig Perlin noise core (engine/zig/noise.zig).
//
// Pure functions: no state, no allocation, no C++ types. The C++ Noise class
// in engine/src/engine/noise delegates to these when BONES_ZIG_NOISE is
// defined; otherwise it keeps the legacy implementation.

#ifndef BONES_ZIG_NOISE_H
#define BONES_ZIG_NOISE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1D, 2D, 3D and 4D Perlin noise (the Noise::NoiseXD functions). */
float bz_noise_1d(float x);
float bz_noise_2d(float x, float y);
float bz_noise_3d(float x, float y, float z);
float bz_noise_4d(float x, float y, float z, float w);

/* Periodic variants (the private Noise::pnoiseXD helpers). px/py/pz/pw must be
   greater than zero. */
float bz_pnoise_1d(float x, int32_t px);
float bz_pnoise_2d(float x, float y, int32_t px, int32_t py);
float bz_pnoise_3d(float x, float y, float z, int32_t px, int32_t py, int32_t pz);
float bz_pnoise_4d(float x, float y, float z, float w, int32_t px, int32_t py, int32_t pz, int32_t pw);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_NOISE_H */
