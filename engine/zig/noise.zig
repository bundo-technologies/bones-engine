// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig Perlin noise core for Bones Engine, with the flat C ABI declared in
//! noise.h.
//!
//! This is a behaviour-preserving port of engine/src/engine/noise/noise.cpp
//! (the public-domain noise1234 implementation by Stefan Gustavson, itself
//! based on Ken Perlin's "Improved Noise"). The arithmetic order, the
//! permutation table and the (deliberately kept) FASTFLOOR quirk are identical
//! to the C++ version, so both produce the same bits.

const std = @import("std");

// ---------------------------------------------------------------- types

/// Mirrors Vector3/Vector3Fast for the geometry helpers: three contiguous f32.
pub const BzNoiseVec3 = extern struct { x: f32, y: f32, z: f32 };

// ------------------------------------------------------------ constants

// The 256-entry permutation, repeated twice like the C++ `perm[512]`.
const perm_base = [256]u8{
    151, 160, 137, 91,  90,  15,  131, 13,  201, 95,  96,  53,  194, 233, 7,   225,
    140, 36,  103, 30,  69,  142, 8,   99,  37,  240, 21,  10,  23,  190, 6,   148,
    247, 120, 234, 75,  0,   26,  197, 62,  94,  252, 219, 203, 117, 35,  11,  32,
    57,  177, 33,  88,  237, 149, 56,  87,  174, 20,  125, 136, 171, 168, 68,  175,
    74,  165, 71,  134, 139, 48,  27,  166, 77,  146, 158, 231, 83,  111, 229, 122,
    60,  211, 133, 230, 220, 105, 92,  41,  55,  46,  245, 40,  244, 102, 143, 54,
    65,  25,  63,  161, 1,   216, 80,  73,  209, 76,  132, 187, 208, 89,  18,  169,
    200, 196, 135, 130, 116, 188, 159, 86,  164, 100, 109, 198, 173, 186, 3,   64,
    52,  217, 226, 250, 124, 123, 5,   202, 38,  147, 118, 126, 255, 82,  85,  212,
    207, 206, 59,  227, 47,  16,  58,  17,  182, 189, 28,  42,  223, 183, 170, 213,
    119, 248, 152, 2,   44,  154, 163, 70,  221, 153, 101, 155, 167, 43,  172, 9,
    129, 22,  39,  253, 19,  98,  108, 110, 79,  113, 224, 232, 178, 185, 112, 104,
    218, 246, 97,  228, 251, 34,  242, 193, 238, 210, 144, 12,  191, 179, 162, 241,
    81,  51,  145, 235, 249, 14,  239, 107, 49,  192, 214, 31,  181, 199, 106, 157,
    184, 84,  204, 176, 115, 121, 50,  45,  127, 4,   150, 254, 138, 236, 205, 93,
    222, 114, 67,  29,  24,  72,  243, 141, 128, 195, 78,  66,  215, 61,  156, 180,
};

const perm: [512]u8 = blk: {
    var p: [512]u8 = undefined;
    for (0..256) |i| {
        p[i] = perm_base[i];
        p[i + 256] = perm_base[i];
    }
    break :blk p;
};

// ------------------------------------------------------------- helpers

inline fn fade(t: f32) f32 {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

inline fn lerp(t: f32, a: f32, b: f32) f32 {
    return a + t * (b - a);
}

/// The C++ FASTFLOOR macro, kept verbatim (including its off-by-one on exact
/// integers): (((int)(x) < (x)) ? ((int)x) : ((int)x - 1)).
inline fn fastfloor(x: f32) i32 {
    const i: i32 = @intFromFloat(x);
    const fi: f32 = @floatFromInt(i);
    return if (fi < x) i else i - 1;
}

inline fn grad1(hash: i32, x: f32) f32 {
    const h: i32 = hash & 15;
    var grad: f32 = @floatFromInt(1 + (h & 7));
    if (h & 8 != 0) grad = -grad;
    return grad * x;
}

inline fn grad2(hash: i32, x: f32, y: f32) f32 {
    const h: i32 = hash & 7;
    const u: f32 = if (h < 4) x else y;
    const v: f32 = if (h < 4) y else x;
    const a: f32 = if (h & 1 != 0) -u else u;
    const b: f32 = if (h & 2 != 0) -2.0 * v else 2.0 * v;
    return a + b;
}

inline fn grad3(hash: i32, x: f32, y: f32, z: f32) f32 {
    const h: i32 = hash & 15;
    const u: f32 = if (h < 8) x else y;
    const v: f32 = if (h < 4) y else if (h == 12 or h == 14) x else z;
    const a: f32 = if (h & 1 != 0) -u else u;
    const b: f32 = if (h & 2 != 0) -v else v;
    return a + b;
}

inline fn grad4(hash: i32, x: f32, y: f32, z: f32, t: f32) f32 {
    const h: i32 = hash & 31;
    const u: f32 = if (h < 24) x else y;
    const v: f32 = if (h < 16) y else z;
    const w: f32 = if (h < 8) z else t;
    const a: f32 = if (h & 1 != 0) -u else u;
    const b: f32 = if (h & 2 != 0) -v else v;
    const c: f32 = if (h & 4 != 0) -w else w;
    return a + b + c;
}

// ---------------------------------------------------------------- 1D

pub export fn bz_noise_1d(x: f32) f32 {
    var ix0: i32 = fastfloor(x);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fx1: f32 = fx0 - 1.0;
    const ix1: i32 = (ix0 + 1) & 0xff;
    ix0 = ix0 & 0xff;

    const s: f32 = fade(fx0);
    const n0: f32 = grad1(perm[@intCast(ix0)], fx0);
    const n1: f32 = grad1(perm[@intCast(ix1)], fx1);
    return 0.188 * lerp(s, n0, n1);
}

pub export fn bz_pnoise_1d(x: f32, px: i32) f32 {
    var ix0: i32 = fastfloor(x);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fx1: f32 = fx0 - 1.0;
    const ix1: i32 = (@rem(ix0 + 1, px)) & 0xff;
    ix0 = @rem(ix0, px) & 0xff;

    const s: f32 = fade(fx0);
    const n0: f32 = grad1(perm[@intCast(ix0)], fx0);
    const n1: f32 = grad1(perm[@intCast(ix1)], fx1);
    return 0.188 * lerp(s, n0, n1);
}

// ---------------------------------------------------------------- 2D

pub export fn bz_noise_2d(x: f32, y: f32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const ix1: i32 = (ix0 + 1) & 0xff;
    const iy1: i32 = (iy0 + 1) & 0xff;
    ix0 = ix0 & 0xff;
    iy0 = iy0 & 0xff;

    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nx0: f32 = grad2(perm[@intCast(ix0 + perm[@intCast(iy0)])], fx0, fy0);
    var nx1: f32 = grad2(perm[@intCast(ix0 + perm[@intCast(iy1)])], fx0, fy1);
    const n0: f32 = lerp(t, nx0, nx1);

    nx0 = grad2(perm[@intCast(ix1 + perm[@intCast(iy0)])], fx1, fy0);
    nx1 = grad2(perm[@intCast(ix1 + perm[@intCast(iy1)])], fx1, fy1);
    const n1: f32 = lerp(t, nx0, nx1);

    return 0.5 - (0.507 * lerp(s, n0, n1) * 1.31) / 2.0;
}

pub export fn bz_pnoise_2d(x: f32, y: f32, px: i32, py: i32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const ix1: i32 = (@rem(ix0 + 1, px)) & 0xff;
    const iy1: i32 = (@rem(iy0 + 1, py)) & 0xff;
    ix0 = @rem(ix0, px) & 0xff;
    iy0 = @rem(iy0, py) & 0xff;

    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nx0: f32 = grad2(perm[@intCast(ix0 + perm[@intCast(iy0)])], fx0, fy0);
    var nx1: f32 = grad2(perm[@intCast(ix0 + perm[@intCast(iy1)])], fx0, fy1);
    const n0: f32 = lerp(t, nx0, nx1);

    nx0 = grad2(perm[@intCast(ix1 + perm[@intCast(iy0)])], fx1, fy0);
    nx1 = grad2(perm[@intCast(ix1 + perm[@intCast(iy1)])], fx1, fy1);
    const n1: f32 = lerp(t, nx0, nx1);

    return 0.507 * lerp(s, n0, n1);
}

// ---------------------------------------------------------------- 3D

pub export fn bz_noise_3d(x: f32, y: f32, z: f32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    var iz0: i32 = fastfloor(z);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fz0: f32 = z - @as(f32, @floatFromInt(iz0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const fz1: f32 = fz0 - 1.0;
    const ix1: i32 = (ix0 + 1) & 0xff;
    const iy1: i32 = (iy0 + 1) & 0xff;
    const iz1: i32 = (iz0 + 1) & 0xff;
    ix0 = ix0 & 0xff;
    iy0 = iy0 & 0xff;
    iz0 = iz0 & 0xff;

    const r: f32 = fade(fz0);
    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nxy0: f32 = grad3(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0)])])], fx0, fy0, fz0);
    var nxy1: f32 = grad3(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1)])])], fx0, fy0, fz1);
    var nx0: f32 = lerp(r, nxy0, nxy1);

    nxy0 = grad3(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0)])])], fx0, fy1, fz0);
    nxy1 = grad3(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1)])])], fx0, fy1, fz1);
    var nx1: f32 = lerp(r, nxy0, nxy1);

    const n0: f32 = lerp(t, nx0, nx1);

    nxy0 = grad3(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0)])])], fx1, fy0, fz0);
    nxy1 = grad3(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1)])])], fx1, fy0, fz1);
    nx0 = lerp(r, nxy0, nxy1);

    nxy0 = grad3(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0)])])], fx1, fy1, fz0);
    nxy1 = grad3(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1)])])], fx1, fy1, fz1);
    nx1 = lerp(r, nxy0, nxy1);

    const n1: f32 = lerp(t, nx0, nx1);

    return 0.936 * lerp(s, n0, n1);
}

pub export fn bz_pnoise_3d(x: f32, y: f32, z: f32, px: i32, py: i32, pz: i32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    var iz0: i32 = fastfloor(z);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fz0: f32 = z - @as(f32, @floatFromInt(iz0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const fz1: f32 = fz0 - 1.0;
    const ix1: i32 = (@rem(ix0 + 1, px)) & 0xff;
    const iy1: i32 = (@rem(iy0 + 1, py)) & 0xff;
    const iz1: i32 = (@rem(iz0 + 1, pz)) & 0xff;
    ix0 = @rem(ix0, px) & 0xff;
    iy0 = @rem(iy0, py) & 0xff;
    iz0 = @rem(iz0, pz) & 0xff;

    const r: f32 = fade(fz0);
    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nxy0: f32 = grad3(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0)])])], fx0, fy0, fz0);
    var nxy1: f32 = grad3(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1)])])], fx0, fy0, fz1);
    var nx0: f32 = lerp(r, nxy0, nxy1);

    nxy0 = grad3(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0)])])], fx0, fy1, fz0);
    nxy1 = grad3(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1)])])], fx0, fy1, fz1);
    var nx1: f32 = lerp(r, nxy0, nxy1);

    const n0: f32 = lerp(t, nx0, nx1);

    nxy0 = grad3(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0)])])], fx1, fy0, fz0);
    nxy1 = grad3(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1)])])], fx1, fy0, fz1);
    nx0 = lerp(r, nxy0, nxy1);

    nxy0 = grad3(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0)])])], fx1, fy1, fz0);
    nxy1 = grad3(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1)])])], fx1, fy1, fz1);
    nx1 = lerp(r, nxy0, nxy1);

    const n1: f32 = lerp(t, nx0, nx1);

    return 0.936 * lerp(s, n0, n1);
}

// ---------------------------------------------------------------- 4D

pub export fn bz_noise_4d(x: f32, y: f32, z: f32, w: f32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    var iz0: i32 = fastfloor(z);
    var iw0: i32 = fastfloor(w);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fz0: f32 = z - @as(f32, @floatFromInt(iz0));
    const fw0: f32 = w - @as(f32, @floatFromInt(iw0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const fz1: f32 = fz0 - 1.0;
    const fw1: f32 = fw0 - 1.0;
    const ix1: i32 = (ix0 + 1) & 0xff;
    const iy1: i32 = (iy0 + 1) & 0xff;
    const iz1: i32 = (iz0 + 1) & 0xff;
    const iw1: i32 = (iw0 + 1) & 0xff;
    ix0 = ix0 & 0xff;
    iy0 = iy0 & 0xff;
    iz0 = iz0 & 0xff;
    iw0 = iw0 & 0xff;

    const q: f32 = fade(fw0);
    const r: f32 = fade(fz0);
    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nxyz0: f32 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx0, fy0, fz0, fw0);
    var nxyz1: f32 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx0, fy0, fz0, fw1);
    var nxy0: f32 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx0, fy0, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx0, fy0, fz1, fw1);
    var nxy1: f32 = lerp(q, nxyz0, nxyz1);

    var nx0: f32 = lerp(r, nxy0, nxy1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx0, fy1, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx0, fy1, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx0, fy1, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx0, fy1, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    var nx1: f32 = lerp(r, nxy0, nxy1);

    const n0: f32 = lerp(t, nx0, nx1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx1, fy0, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx1, fy0, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx1, fy0, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx1, fy0, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    nx0 = lerp(r, nxy0, nxy1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx1, fy1, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx1, fy1, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx1, fy1, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx1, fy1, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    nx1 = lerp(r, nxy0, nxy1);

    const n1: f32 = lerp(t, nx0, nx1);

    return 0.87 * lerp(s, n0, n1);
}

pub export fn bz_pnoise_4d(x: f32, y: f32, z: f32, w: f32, px: i32, py: i32, pz: i32, pw: i32) f32 {
    var ix0: i32 = fastfloor(x);
    var iy0: i32 = fastfloor(y);
    var iz0: i32 = fastfloor(z);
    var iw0: i32 = fastfloor(w);
    const fx0: f32 = x - @as(f32, @floatFromInt(ix0));
    const fy0: f32 = y - @as(f32, @floatFromInt(iy0));
    const fz0: f32 = z - @as(f32, @floatFromInt(iz0));
    const fw0: f32 = w - @as(f32, @floatFromInt(iw0));
    const fx1: f32 = fx0 - 1.0;
    const fy1: f32 = fy0 - 1.0;
    const fz1: f32 = fz0 - 1.0;
    const fw1: f32 = fw0 - 1.0;
    const ix1: i32 = (@rem(ix0 + 1, px)) & 0xff;
    const iy1: i32 = (@rem(iy0 + 1, py)) & 0xff;
    const iz1: i32 = (@rem(iz0 + 1, pz)) & 0xff;
    const iw1: i32 = (@rem(iw0 + 1, pw)) & 0xff;
    ix0 = @rem(ix0, px) & 0xff;
    iy0 = @rem(iy0, py) & 0xff;
    iz0 = @rem(iz0, pz) & 0xff;
    iw0 = @rem(iw0, pw) & 0xff;

    const q: f32 = fade(fw0);
    const r: f32 = fade(fz0);
    const t: f32 = fade(fy0);
    const s: f32 = fade(fx0);

    var nxyz0: f32 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx0, fy0, fz0, fw0);
    var nxyz1: f32 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx0, fy0, fz0, fw1);
    var nxy0: f32 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx0, fy0, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx0, fy0, fz1, fw1);
    var nxy1: f32 = lerp(q, nxyz0, nxyz1);

    var nx0: f32 = lerp(r, nxy0, nxy1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx0, fy1, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx0, fy1, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx0, fy1, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix0 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx0, fy1, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    var nx1: f32 = lerp(r, nxy0, nxy1);

    const n0: f32 = lerp(t, nx0, nx1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx1, fy0, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx1, fy0, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx1, fy0, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy0 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx1, fy0, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    nx0 = lerp(r, nxy0, nxy1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw0)])])])], fx1, fy1, fz0, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz0 + perm[@intCast(iw1)])])])], fx1, fy1, fz0, fw1);
    nxy0 = lerp(q, nxyz0, nxyz1);

    nxyz0 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw0)])])])], fx1, fy1, fz1, fw0);
    nxyz1 = grad4(perm[@intCast(ix1 + perm[@intCast(iy1 + perm[@intCast(iz1 + perm[@intCast(iw1)])])])], fx1, fy1, fz1, fw1);
    nxy1 = lerp(q, nxyz0, nxyz1);

    nx1 = lerp(r, nxy0, nxy1);

    const n1: f32 = lerp(t, nx0, nx1);

    return 0.87 * lerp(s, n0, n1);
}

// --------------------------------------------------------------- tests

const testing = std.testing;

test "noise matches the C++ implementation at known points" {
    // Values printed by the C++ Noise class (noise.cpp) at these inputs.
    const cases_1d = [_]struct { x: f32, expected: f32 }{
        .{ .x = 0.0, .expected = 0.0 },
        .{ .x = 0.1, .expected = 0.147664219 },
        .{ .x = 0.5, .expected = 0.328999996 },
        .{ .x = 1.0, .expected = 0.0 },
        .{ .x = 1.5, .expected = 0.141000003 },
        .{ .x = -0.3, .expected = -0.270311654 },
        .{ .x = 2.75, .expected = 0.139347658 },
        .{ .x = 10.25, .expected = -0.0454394519 },
    };
    for (cases_1d) |c| try testing.expectApproxEqAbs(c.expected, bz_noise_1d(c.x), 1e-6);

    const cases_2d = [_]struct { x: f32, y: f32, expected: f32 }{
        .{ .x = 0.0, .y = 0.0, .expected = 0.5 },
        .{ .x = 0.1, .y = 0.2, .expected = 0.390561998 },
        .{ .x = 0.5, .y = 0.5, .expected = 0.5 },
        .{ .x = 1.0, .y = 1.0, .expected = 0.5 },
        .{ .x = 1.5, .y = -0.3, .expected = 0.810422421 },
        .{ .x = 2.75, .y = 3.25, .expected = 0.476834595 },
        .{ .x = -1.25, .y = 0.75, .expected = 0.574125111 },
        .{ .x = 10.25, .y = -4.5, .expected = 0.70325613 },
    };
    for (cases_2d) |c| try testing.expectApproxEqAbs(c.expected, bz_noise_2d(c.x, c.y), 1e-6);

    const cases_3d = [_]struct { x: f32, y: f32, z: f32, expected: f32 }{
        .{ .x = 0.0, .y = 0.0, .z = 0.0, .expected = 0.0 },
        .{ .x = 0.1, .y = 0.2, .z = 0.3, .expected = 0.371087819 },
        .{ .x = 0.5, .y = 0.5, .z = 0.5, .expected = 0.233999997 },
        .{ .x = 1.0, .y = 1.0, .z = 1.0, .expected = 0.0 },
        .{ .x = 1.5, .y = -0.3, .z = 2.25, .expected = -0.137816086 },
        .{ .x = -1.25, .y = 0.75, .z = -2.5, .expected = -0.468073636 },
    };
    for (cases_3d) |c| try testing.expectApproxEqAbs(c.expected, bz_noise_3d(c.x, c.y, c.z), 1e-6);

    const cases_4d = [_]struct { x: f32, y: f32, z: f32, w: f32, expected: f32 }{
        .{ .x = 0.0, .y = 0.0, .z = 0.0, .w = 0.0, .expected = 0.0 },
        .{ .x = 0.1, .y = 0.2, .z = 0.3, .w = 0.4, .expected = 0.49041605 },
        .{ .x = 0.5, .y = 0.5, .z = 0.5, .w = 0.5, .expected = 0.326250017 },
        .{ .x = 1.0, .y = 1.0, .z = 1.0, .w = 1.0, .expected = 0.0 },
        .{ .x = 1.5, .y = -0.3, .z = 2.25, .w = 0.125, .expected = -0.13307333 },
        .{ .x = -1.25, .y = 0.75, .z = -2.5, .w = 3.5, .expected = -0.0375232399 },
    };
    for (cases_4d) |c| try testing.expectApproxEqAbs(c.expected, bz_noise_4d(c.x, c.y, c.z, c.w), 1e-6);
}

test "noise is deterministic and stays in the documented range" {
    var i: i32 = -200;
    while (i <= 200) : (i += 1) {
        const x: f32 = @as(f32, @floatFromInt(i)) * 0.137;
        const n1 = bz_noise_1d(x);
        try testing.expectEqual(n1, bz_noise_1d(x));
        try testing.expect(n1 >= -1.0 and n1 <= 1.0);

        const n2 = bz_noise_2d(x, -x * 0.5);
        try testing.expect(n2 >= -1.0 and n2 <= 1.0);

        const n3 = bz_noise_3d(x, x * 0.25, -x);
        try testing.expect(n3 >= -1.0 and n3 <= 1.0);

        const n4 = bz_noise_4d(x, -x, x * 0.5, x * 0.125);
        try testing.expect(n4 >= -1.0 and n4 <= 1.0);
    }
}

test "periodic noise repeats with the period" {
    var i: i32 = 0;
    while (i < 30) : (i += 1) {
        const x: f32 = @as(f32, @floatFromInt(i)) * 0.23 + 0.05;
        try testing.expectApproxEqAbs(bz_pnoise_1d(x, 4), bz_pnoise_1d(x + 4.0, 4), 1e-5);
        try testing.expectApproxEqAbs(bz_pnoise_2d(x, x * 0.5, 4, 6), bz_pnoise_2d(x + 4.0, x * 0.5 + 6.0, 4, 6), 1e-5);
        // Negative coordinates are not periodic in the C++ original either:
        // (-1 % p) & 0xff wraps differently from (p - 1), so keep them positive.
        try testing.expectApproxEqAbs(bz_pnoise_3d(x, x * 0.5, x, 3, 4, 5), bz_pnoise_3d(x + 3.0, x * 0.5 + 4.0, x + 5.0, 3, 4, 5), 1e-5);
        try testing.expectApproxEqAbs(bz_pnoise_4d(x, x * 0.5, x, x * 0.25, 3, 4, 5, 6), bz_pnoise_4d(x + 3.0, x * 0.5 + 4.0, x + 5.0, x * 0.25 + 6.0, 3, 4, 5, 6), 1e-5);
    }
}

test "C ABI vector layout" {
    try testing.expectEqual(@as(usize, 12), @sizeOf(BzNoiseVec3));
    try testing.expectEqual(@as(usize, 4), @alignOf(BzNoiseVec3));
}
