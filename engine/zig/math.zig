// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig math core for Bones Engine, with the flat C ABI declared in math.h.
//!
//! This is a behaviour-preserving port of engine/src/engine/math: the vector
//! and quaternion functions reproduce the C++ classes (including their
//! normalization rules), while the matrix functions reproduce the GLM
//! conventions the C++ engine relies on (right-handed, column-major, depth
//! -1..1 by default and 0..1 for the _zo variants).

const std = @import("std");

pub const PI: f32 = 3.14159265359;

// ------------------------------------------------------------------ types

pub const BonesVec2 = extern struct { x: f32, y: f32 };
pub const BonesVec2Int = extern struct { x: c_int, y: c_int };
pub const BonesVec3 = extern struct { x: f32, y: f32, z: f32 };
pub const BonesVec4 = extern struct { x: f32, y: f32, z: f32, w: f32 };
pub const BonesQuat = extern struct { x: f32, y: f32, z: f32, w: f32 };
pub const BonesMat4 = extern struct { m: [16]f32 };

// ----------------------------------------------------------------- helpers

inline fn sqrt(x: f32) f32 {
    return std.math.sqrt(x);
}
inline fn vmin(a: f32, b: f32) f32 {
    return @min(a, b);
}
inline fn vmax(a: f32, b: f32) f32 {
    return @max(a, b);
}

fn quatNormalizeRaw(q: BonesQuat) BonesQuat {
    const length = sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (length > 0.0) {
        const inv = 1.0 / length;
        return .{ .x = q.x * inv, .y = q.y * inv, .z = q.z * inv, .w = q.w * inv };
    }
    return q;
}

fn vec3Cross(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return .{
        .x = a.y * b.z - a.z * b.y,
        .y = a.z * b.x - a.x * b.z,
        .z = a.x * b.y - a.y * b.x,
    };
}

fn vec3Dot(a: BonesVec3, b: BonesVec3) f32 {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

fn vec3Normalized(a: BonesVec3) BonesVec3 {
    const ls = a.x * a.x + a.y * a.y + a.z * a.z;
    if (ls != 0) {
        const length = sqrt(ls);
        return .{ .x = a.x / length, .y = a.y / length, .z = a.z / length };
    }
    return .{ .x = 0, .y = 0, .z = 0 };
}

// -------------------------------------------------------------- math =====

pub export fn bones_math_lerp(a: f32, b: f32, t: f32) f32 {
    return a + t * (b - a);
}

pub export fn bones_math_clamp(value: f32, min: f32, max: f32) f32 {
    var v = value;
    if (v < min) {
        v = min;
    } else if (v > max) {
        v = max;
    }
    return v;
}

// ------------------------------------------------------------ vec2 =======

pub export fn bones_vec2_make(x: f32, y: f32) BonesVec2 {
    return .{ .x = x, .y = y };
}
pub export fn bones_vec2_add(a: BonesVec2, b: BonesVec2) BonesVec2 {
    return .{ .x = a.x + b.x, .y = a.y + b.y };
}
pub export fn bones_vec2_sub(a: BonesVec2, b: BonesVec2) BonesVec2 {
    return .{ .x = a.x - b.x, .y = a.y - b.y };
}
pub export fn bones_vec2_neg(a: BonesVec2) BonesVec2 {
    return .{ .x = -a.x, .y = -a.y };
}
pub export fn bones_vec2_mul(a: BonesVec2, b: BonesVec2) BonesVec2 {
    return .{ .x = a.x * b.x, .y = a.y * b.y };
}
pub export fn bones_vec2_mul_scalar(a: BonesVec2, s: f32) BonesVec2 {
    return .{ .x = a.x * s, .y = a.y * s };
}
pub export fn bones_vec2_div(a: BonesVec2, b: BonesVec2) BonesVec2 {
    return .{ .x = a.x / b.x, .y = a.y / b.y };
}
pub export fn bones_vec2_div_scalar(a: BonesVec2, s: f32) BonesVec2 {
    return .{ .x = a.x / s, .y = a.y / s };
}
pub export fn bones_vec2_dot(a: BonesVec2, b: BonesVec2) f32 {
    return a.x * b.x + a.y * b.y;
}
pub export fn bones_vec2_magnitude(a: BonesVec2) f32 {
    return sqrt(a.x * a.x + a.y * a.y);
}
pub export fn bones_vec2_squared_magnitude(a: BonesVec2) f32 {
    return a.x * a.x + a.y * a.y;
}
pub export fn bones_vec2_normalized(a: BonesVec2) BonesVec2 {
    const ls = a.x * a.x + a.y * a.y;
    var inv_norm: f32 = 0;
    if (ls != 0) inv_norm = 1.0 / sqrt(ls);
    return .{ .x = a.x * inv_norm, .y = a.y * inv_norm };
}
pub export fn bones_vec2_distance(a: BonesVec2, b: BonesVec2) f32 {
    const xd = a.x - b.x;
    const yd = a.y - b.y;
    return sqrt(xd * xd + yd * yd);
}
pub export fn bones_vec2_lerp(a: BonesVec2, b: BonesVec2, t: f32) BonesVec2 {
    // a + (b - a) * t
    const d = bones_vec2_sub(b, a);
    const s = bones_vec2_mul_scalar(d, t);
    return bones_vec2_add(a, s);
}
pub export fn bones_vec2_min(a: BonesVec2) f32 {
    return vmin(a.x, a.y);
}
pub export fn bones_vec2_max(a: BonesVec2) f32 {
    return vmax(a.x, a.y);
}

// ------------------------------------------------------------ vec2int ====

pub export fn bones_vec2_int_make(x: c_int, y: c_int) BonesVec2Int {
    return .{ .x = x, .y = y };
}
pub export fn bones_vec2_int_add(a: BonesVec2Int, b: BonesVec2Int) BonesVec2Int {
    return .{ .x = a.x + b.x, .y = a.y + b.y };
}
pub export fn bones_vec2_int_sub(a: BonesVec2Int, b: BonesVec2Int) BonesVec2Int {
    return .{ .x = a.x - b.x, .y = a.y - b.y };
}
pub export fn bones_vec2_int_neg(a: BonesVec2Int) BonesVec2Int {
    return .{ .x = -a.x, .y = -a.y };
}
pub export fn bones_vec2_int_mul_scalar(a: BonesVec2Int, s: f32) BonesVec2Int {
    return .{ .x = @intFromFloat(@as(f32, @floatFromInt(a.x)) * s), .y = @intFromFloat(@as(f32, @floatFromInt(a.y)) * s) };
}
pub export fn bones_vec2_int_div_scalar(a: BonesVec2Int, s: f32) BonesVec2Int {
    return .{ .x = @intFromFloat(@as(f32, @floatFromInt(a.x)) / s), .y = @intFromFloat(@as(f32, @floatFromInt(a.y)) / s) };
}
pub export fn bones_vec2_int_magnitude(a: BonesVec2Int) f32 {
    return sqrt(@as(f32, @floatFromInt(a.x * a.x + a.y * a.y)));
}
pub export fn bones_vec2_int_squared_magnitude(a: BonesVec2Int) f32 {
    return @floatFromInt(a.x * a.x + a.y * a.y);
}
pub export fn bones_vec2_int_distance(a: BonesVec2Int, b: BonesVec2Int) f32 {
    const xd: f32 = @floatFromInt(a.x - b.x);
    const yd: f32 = @floatFromInt(a.y - b.y);
    return sqrt(xd * xd + yd * yd);
}
pub export fn bones_vec2_int_min(a: BonesVec2Int) c_int {
    return @min(a.x, a.y);
}
pub export fn bones_vec2_int_max(a: BonesVec2Int) c_int {
    return @max(a.x, a.y);
}

// ------------------------------------------------------------ vec3 =======

pub export fn bones_vec3_make(x: f32, y: f32, z: f32) BonesVec3 {
    return .{ .x = x, .y = y, .z = z };
}
pub export fn bones_vec3_add(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return .{ .x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z };
}
pub export fn bones_vec3_sub(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return .{ .x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z };
}
pub export fn bones_vec3_neg(a: BonesVec3) BonesVec3 {
    return .{ .x = -a.x, .y = -a.y, .z = -a.z };
}
pub export fn bones_vec3_mul(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return .{ .x = a.x * b.x, .y = a.y * b.y, .z = a.z * b.z };
}
pub export fn bones_vec3_mul_scalar(a: BonesVec3, s: f32) BonesVec3 {
    return .{ .x = a.x * s, .y = a.y * s, .z = a.z * s };
}
pub export fn bones_vec3_div(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return .{ .x = a.x / b.x, .y = a.y / b.y, .z = a.z / b.z };
}
pub export fn bones_vec3_div_scalar(a: BonesVec3, s: f32) BonesVec3 {
    return .{ .x = a.x / s, .y = a.y / s, .z = a.z / s };
}
pub export fn bones_vec3_dot(a: BonesVec3, b: BonesVec3) f32 {
    return vec3Dot(a, b);
}
pub export fn bones_vec3_cross(a: BonesVec3, b: BonesVec3) BonesVec3 {
    return vec3Cross(a, b);
}
pub export fn bones_vec3_magnitude(a: BonesVec3) f32 {
    return sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}
pub export fn bones_vec3_squared_magnitude(a: BonesVec3) f32 {
    return a.x * a.x + a.y * a.y + a.z * a.z;
}
pub export fn bones_vec3_normalized(a: BonesVec3) BonesVec3 {
    return vec3Normalized(a);
}
pub export fn bones_vec3_distance(a: BonesVec3, b: BonesVec3) f32 {
    const xd = a.x - b.x;
    const yd = a.y - b.y;
    const zd = a.z - b.z;
    return sqrt(xd * xd + yd * yd + zd * zd);
}
pub export fn bones_vec3_lerp(a: BonesVec3, b: BonesVec3, t: f32) BonesVec3 {
    const d = bones_vec3_sub(b, a);
    const s = bones_vec3_mul_scalar(d, t);
    return bones_vec3_add(a, s);
}
pub export fn bones_vec3_look_at(from: BonesVec3, to: BonesVec3) BonesVec3 {
    const xdis = to.x - from.x;
    const ydis = to.y - from.y;
    const zdis = to.z - from.z;
    const xzdis = sqrt(xdis * xdis + zdis * zdis);
    return .{
        .x = (-std.math.atan2(ydis, xzdis)) * 180 / PI,
        .y = (-(std.math.atan2(-xdis, zdis))) * 180 / PI,
        .z = 0,
    };
}
pub export fn bones_vec3_min(a: BonesVec3) f32 {
    return vmin(vmin(a.x, a.y), a.z);
}
pub export fn bones_vec3_max(a: BonesVec3) f32 {
    return vmax(vmax(a.x, a.y), a.z);
}

// ------------------------------------------------------------ vec4 =======

pub export fn bones_vec4_make(x: f32, y: f32, z: f32, w: f32) BonesVec4 {
    return .{ .x = x, .y = y, .z = z, .w = w };
}
pub export fn bones_vec4_add(a: BonesVec4, b: BonesVec4) BonesVec4 {
    return .{ .x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z, .w = a.w + b.w };
}
pub export fn bones_vec4_sub(a: BonesVec4, b: BonesVec4) BonesVec4 {
    return .{ .x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z, .w = a.w - b.w };
}
pub export fn bones_vec4_neg(a: BonesVec4) BonesVec4 {
    return .{ .x = -a.x, .y = -a.y, .z = -a.z, .w = -a.w };
}
pub export fn bones_vec4_mul(a: BonesVec4, b: BonesVec4) BonesVec4 {
    return .{ .x = a.x * b.x, .y = a.y * b.y, .z = a.z * b.z, .w = a.w * b.w };
}
pub export fn bones_vec4_mul_scalar(a: BonesVec4, s: f32) BonesVec4 {
    return .{ .x = a.x * s, .y = a.y * s, .z = a.z * s, .w = a.w * s };
}
pub export fn bones_vec4_div(a: BonesVec4, b: BonesVec4) BonesVec4 {
    return .{ .x = a.x / b.x, .y = a.y / b.y, .z = a.z / b.z, .w = a.w / b.w };
}
pub export fn bones_vec4_div_scalar(a: BonesVec4, s: f32) BonesVec4 {
    return .{ .x = a.x / s, .y = a.y / s, .z = a.z / s, .w = a.w / s };
}
pub export fn bones_vec4_dot(a: BonesVec4, b: BonesVec4) f32 {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}
pub export fn bones_vec4_magnitude(a: BonesVec4) f32 {
    return sqrt(a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w);
}
pub export fn bones_vec4_squared_magnitude(a: BonesVec4) f32 {
    return a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w;
}
pub export fn bones_vec4_normalized(a: BonesVec4) BonesVec4 {
    const ls = a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w;
    if (ls != 0) {
        const length = sqrt(ls);
        return .{ .x = a.x / length, .y = a.y / length, .z = a.z / length, .w = a.w / length };
    }
    return .{ .x = 0, .y = 0, .z = 0, .w = 0 };
}
pub export fn bones_vec4_lerp(a: BonesVec4, b: BonesVec4, t: f32) BonesVec4 {
    const d = bones_vec4_sub(b, a);
    const s = bones_vec4_mul_scalar(d, t);
    return bones_vec4_add(a, s);
}
pub export fn bones_vec4_min(a: BonesVec4) f32 {
    return vmin(vmin(vmin(a.x, a.y), a.z), a.w);
}
pub export fn bones_vec4_max(a: BonesVec4) f32 {
    return vmax(vmax(vmax(a.x, a.y), a.z), a.w);
}

// -------------------------------------------------------- quaternion =====

pub export fn bones_quat_make(x: f32, y: f32, z: f32, w: f32) BonesQuat {
    return quatNormalizeRaw(.{ .x = x, .y = y, .z = z, .w = w });
}
pub export fn bones_quat_raw(x: f32, y: f32, z: f32, w: f32) BonesQuat {
    return .{ .x = x, .y = y, .z = z, .w = w };
}
pub export fn bones_quat_identity() BonesQuat {
    return .{ .x = 0, .y = 0, .z = 0, .w = 1 };
}
pub export fn bones_quat_normalize(q: BonesQuat) BonesQuat {
    return quatNormalizeRaw(q);
}
pub export fn bones_quat_normalized(q: BonesQuat) BonesQuat {
    return quatNormalizeRaw(quatNormalizeRaw(q));
}
pub export fn bones_quat_dot(a: BonesQuat, b: BonesQuat) f32 {
    return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
}
pub export fn bones_quat_mul(a: BonesQuat, b: BonesQuat) BonesQuat {
    const raw = BonesQuat{
        .x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        .y = a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
        .z = a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x,
        .w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
    return quatNormalizeRaw(raw);
}
pub export fn bones_quat_lerp(a: BonesQuat, b: BonesQuat, t: f32) BonesQuat {
    var corrected = b;
    if (bones_quat_dot(a, b) < 0.0) {
        corrected.w = -b.w;
        corrected.x = -b.x;
        corrected.y = -b.y;
        corrected.z = -b.z;
    }
    const result = BonesQuat{
        .x = a.x - t * (a.x - corrected.x),
        .y = a.y - t * (a.y - corrected.y),
        .z = a.z - t * (a.z - corrected.z),
        .w = a.w - t * (a.w - corrected.w),
    };
    return quatNormalizeRaw(result);
}
pub export fn bones_quat_angle_axis(angle_degrees: f32, axis: BonesVec3) BonesQuat {
    const rad = angle_degrees * PI / 180.0;
    const s = @sin(rad / 2);
    const c = @cos(rad / 2);
    return bones_quat_make(axis.x * s, axis.y * s, axis.z * s, c);
}
pub export fn bones_quat_euler(x_degrees: f32, y_degrees: f32, z_degrees: f32) BonesQuat {
    // glm::quat(glm::vec3(z, x, y) in radians), then the engine's component
    // swap (x = q4.y, y = q4.z, z = q4.x, w = q4.w). No normalization, like
    // Quaternion::Euler.
    const ex = z_degrees / 180.0 * PI;
    const ey = x_degrees / 180.0 * PI;
    const ez = y_degrees / 180.0 * PI;
    const cx = @cos(ex * 0.5);
    const cy = @cos(ey * 0.5);
    const cz = @cos(ez * 0.5);
    const sx = @sin(ex * 0.5);
    const sy = @sin(ey * 0.5);
    const sz = @sin(ez * 0.5);
    const q4w = cx * cy * cz + sx * sy * sz;
    const q4x = sx * cy * cz - cx * sy * sz;
    const q4y = cx * sy * cz + sx * cy * sz;
    const q4z = cx * cy * sz - sx * sy * cz;
    return .{ .x = q4y, .y = q4z, .z = q4x, .w = q4w };
}
pub export fn bones_quat_to_euler(q: BonesQuat) BonesVec3 {
    // glm::eulerAngles(glm::quat(w, y, x, z)), then degrees and
    // Vector3(euler.y, euler.x, euler.z).
    const qx = q.y;
    const qy = q.x;
    const qz = q.z;
    const qw = q.w;
    const eps: f32 = std.math.floatEps(f32);

    // pitch
    const py = 2.0 * (qy * qz + qw * qx);
    const px = qw * qw - qx * qx - qy * qy + qz * qz;
    const pitch = if (@abs(px) < eps and @abs(py) < eps)
        2.0 * std.math.atan2(qx, qw)
    else
        std.math.atan2(py, px);

    // yaw
    const yaw = std.math.asin(bones_math_clamp(-2.0 * (qx * qz - qw * qy), -1.0, 1.0));

    // roll
    const ry = 2.0 * (qx * qy + qw * qz);
    const rx = qw * qw + qx * qx - qy * qy - qz * qz;
    const roll = if (@abs(rx) < eps and @abs(ry) < eps)
        @as(f32, 0)
    else
        std.math.atan2(ry, rx);

    const rad_to_deg = 180.0 / PI;
    return .{ .x = yaw * rad_to_deg, .y = pitch * rad_to_deg, .z = roll * rad_to_deg };
}
pub export fn bones_quat_inverse(q: BonesQuat) BonesQuat {
    const norm_sq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return quatNormalizeRaw(.{
        .x = -q.x / norm_sq,
        .y = -q.y / norm_sq,
        .z = -q.z / norm_sq,
        .w = q.w / norm_sq,
    });
}
pub export fn bones_quat_forward(q: BonesQuat) BonesVec3 {
    return .{
        .x = 2 * (q.x * q.z + q.w * q.y),
        .y = 2 * (q.y * q.z - q.w * q.x),
        .z = 1 - 2 * (q.x * q.x + q.y * q.y),
    };
}
pub export fn bones_quat_up(q: BonesQuat) BonesVec3 {
    return .{
        .x = 2 * (q.x * q.y - q.w * q.z),
        .y = 1 - 2 * (q.x * q.x + q.z * q.z),
        .z = 2 * (q.y * q.z + q.w * q.x),
    };
}
pub export fn bones_quat_right(q: BonesQuat) BonesVec3 {
    return .{
        .x = 1 - 2 * (q.y * q.y + q.z * q.z),
        .y = 2 * (q.x * q.y + q.w * q.z),
        .z = 2 * (q.x * q.z - q.w * q.y),
    };
}
pub export fn bones_quat_rotate_vec3(q: BonesQuat, v: BonesVec3) BonesVec3 {
    const qv = BonesVec3{ .x = q.x, .y = q.y, .z = q.z };
    const uv = vec3Cross(qv, v);
    const uuv = vec3Cross(qv, uv);
    const a = bones_vec3_mul_scalar(uv, q.w);
    const b = bones_vec3_add(a, uuv);
    const c = bones_vec3_mul_scalar(b, 2.0);
    return bones_vec3_add(v, c);
}

// ------------------------------------------------------------ matrix =====

pub export fn bones_mat4_identity() BonesMat4 {
    var r = BonesMat4{ .m = std.mem.zeroes([16]f32) };
    r.m[0] = 1;
    r.m[5] = 1;
    r.m[10] = 1;
    r.m[15] = 1;
    return r;
}

pub export fn bones_mat4_multiply(a: BonesMat4, b: BonesMat4) BonesMat4 {
    var r = BonesMat4{ .m = std.mem.zeroes([16]f32) };
    var col: usize = 0;
    while (col < 4) : (col += 1) {
        var row: usize = 0;
        while (row < 4) : (row += 1) {
            var s: f32 = 0;
            var k: usize = 0;
            while (k < 4) : (k += 1) {
                s += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            r.m[col * 4 + row] = s;
        }
    }
    return r;
}

pub export fn bones_mat4_transpose(m: BonesMat4) BonesMat4 {
    var r: BonesMat4 = undefined;
    var col: usize = 0;
    while (col < 4) : (col += 1) {
        var row: usize = 0;
        while (row < 4) : (row += 1) {
            r.m[col * 4 + row] = m.m[row * 4 + col];
        }
    }
    return r;
}

pub export fn bones_mat4_inverse(m: BonesMat4) BonesMat4 {
    // Cofactor inverse written on the flat array. The flat array is read
    // row-major by this algorithm; since the input is a column-major matrix,
    // the result is the column-major inverse of the original.
    const a = m.m;
    var inv: [16]f32 = undefined;

    inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];

    const det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    const inv_det = 1.0 / det;
    var r: BonesMat4 = undefined;
    var i: usize = 0;
    while (i < 16) : (i += 1) r.m[i] = inv[i] * inv_det;
    return r;
}

pub export fn bones_mat4_translate(m: BonesMat4, v: BonesVec3) BonesMat4 {
    var r = m;
    var i: usize = 0;
    while (i < 4) : (i += 1) {
        r.m[12 + i] = m.m[i] * v.x + m.m[4 + i] * v.y + m.m[8 + i] * v.z + m.m[12 + i];
    }
    return r;
}

pub export fn bones_mat4_scale(m: BonesMat4, v: BonesVec3) BonesMat4 {
    var r = m;
    const s = [3]f32{ v.x, v.y, v.z };
    var col: usize = 0;
    while (col < 3) : (col += 1) {
        var row: usize = 0;
        while (row < 4) : (row += 1) r.m[col * 4 + row] = m.m[col * 4 + row] * s[col];
    }
    return r;
}

pub export fn bones_mat4_rotate(m: BonesMat4, angle_radians: f32, axis: BonesVec3) BonesMat4 {
    // Same as glm::rotate.
    const a = angle_radians;
    const c = @cos(a);
    const s = @sin(a);
    const ax = vec3Normalized(axis);
    const temp = BonesVec3{
        .x = (1.0 - c) * ax.x,
        .y = (1.0 - c) * ax.y,
        .z = (1.0 - c) * ax.z,
    };

    var rot = BonesMat4{ .m = std.mem.zeroes([16]f32) };
    rot.m[0] = c + temp.x * ax.x;
    rot.m[1] = temp.x * ax.y + s * ax.z;
    rot.m[2] = temp.x * ax.z - s * ax.y;

    rot.m[4] = temp.y * ax.x - s * ax.z;
    rot.m[5] = c + temp.y * ax.y;
    rot.m[6] = temp.y * ax.z + s * ax.x;

    rot.m[8] = temp.z * ax.x + s * ax.y;
    rot.m[9] = temp.z * ax.y - s * ax.x;
    rot.m[10] = c + temp.z * ax.z;
    rot.m[15] = 1;

    var r: BonesMat4 = undefined;
    var col: usize = 0;
    while (col < 3) : (col += 1) {
        var row: usize = 0;
        while (row < 4) : (row += 1) {
            r.m[col * 4 + row] = m.m[row] * rot.m[col * 4 + 0] +
                m.m[4 + row] * rot.m[col * 4 + 1] +
                m.m[8 + row] * rot.m[col * 4 + 2];
        }
    }
    var row: usize = 0;
    while (row < 4) : (row += 1) r.m[12 + row] = m.m[12 + row];
    return r;
}

pub export fn bones_mat4_from_quat(q: BonesQuat) BonesMat4 {
    // glm::mat4_cast(glm::quat(q.w, q.x, q.y, q.z)) expressed in the engine's
    // (x, y, z, w) component order.
    var r = bones_mat4_identity();
    const qxx = q.x * q.x;
    const qyy = q.y * q.y;
    const qzz = q.z * q.z;
    const qxz = q.x * q.z;
    const qxy = q.x * q.y;
    const qyz = q.y * q.z;
    const qwx = q.w * q.x;
    const qwy = q.w * q.y;
    const qwz = q.w * q.z;

    r.m[0] = 1 - 2 * (qyy + qzz);
    r.m[1] = 2 * (qxy + qwz);
    r.m[2] = 2 * (qxz - qwy);

    r.m[4] = 2 * (qxy - qwz);
    r.m[5] = 1 - 2 * (qxx + qzz);
    r.m[6] = 2 * (qyz + qwx);

    r.m[8] = 2 * (qxz + qwy);
    r.m[9] = 2 * (qyz - qwx);
    r.m[10] = 1 - 2 * (qxx + qyy);
    return r;
}

pub export fn bones_mat4_to_quat(m: BonesMat4) BonesQuat {
    // glm::quat_cast of the upper-left 3x3, with m[column][row] = m.m[col*4+row].
    const m00 = m.m[0];
    const m01 = m.m[1];
    const m02 = m.m[2];
    const m10 = m.m[4];
    const m11 = m.m[5];
    const m12 = m.m[6];
    const m20 = m.m[8];
    const m21 = m.m[9];
    const m22 = m.m[10];

    const four_x = m00 - m11 - m22;
    const four_y = m11 - m00 - m22;
    const four_z = m22 - m00 - m11;
    const four_w = m00 + m11 + m22;

    var biggest_index: u2 = 0;
    var biggest = four_w;
    if (four_x > biggest) {
        biggest = four_x;
        biggest_index = 1;
    }
    if (four_y > biggest) {
        biggest = four_y;
        biggest_index = 2;
    }
    if (four_z > biggest) {
        biggest = four_z;
        biggest_index = 3;
    }

    const biggest_val = sqrt(biggest + 1.0) * 0.5;
    const mult = 0.25 / biggest_val;
    return switch (biggest_index) {
        0 => .{ .w = biggest_val, .x = (m12 - m21) * mult, .y = (m20 - m02) * mult, .z = (m01 - m10) * mult },
        1 => .{ .x = biggest_val, .w = (m12 - m21) * mult, .y = (m01 + m10) * mult, .z = (m20 + m02) * mult },
        2 => .{ .y = biggest_val, .w = (m20 - m02) * mult, .x = (m01 + m10) * mult, .z = (m12 + m21) * mult },
        else => .{ .z = biggest_val, .w = (m01 - m10) * mult, .x = (m20 + m02) * mult, .y = (m12 + m21) * mult },
    };
}

pub export fn bones_mat4_perspective(fovy_radians: f32, aspect: f32, near: f32, far: f32) BonesMat4 {
    // glm::perspective with GLM's default clip control (RH, depth -1..1).
    const tan_half = @tan(fovy_radians / 2);
    var r = BonesMat4{ .m = std.mem.zeroes([16]f32) };
    r.m[0] = 1.0 / (aspect * tan_half);
    r.m[5] = 1.0 / tan_half;
    r.m[10] = -(far + near) / (far - near);
    r.m[11] = -1.0;
    r.m[14] = -(2.0 * far * near) / (far - near);
    return r;
}

pub export fn bones_mat4_perspective_zo(fovy_radians: f32, aspect: f32, near: f32, far: f32) BonesMat4 {
    // GLM's perspectiveRH_ZO (zero-to-one depth, for Vulkan).
    const tan_half = @tan(fovy_radians / 2);
    var r = BonesMat4{ .m = std.mem.zeroes([16]f32) };
    r.m[0] = 1.0 / (aspect * tan_half);
    r.m[5] = 1.0 / tan_half;
    r.m[10] = far / (near - far);
    r.m[11] = -1.0;
    r.m[14] = -(far * near) / (far - near);
    return r;
}

pub export fn bones_mat4_ortho(left: f32, right: f32, bottom: f32, top: f32, near: f32, far: f32) BonesMat4 {
    // glm::ortho with GLM's default clip control (RH, depth -1..1).
    var r = bones_mat4_identity();
    r.m[0] = 2.0 / (right - left);
    r.m[5] = 2.0 / (top - bottom);
    r.m[10] = -2.0 / (far - near);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -(far + near) / (far - near);
    return r;
}

pub export fn bones_mat4_ortho_zo(left: f32, right: f32, bottom: f32, top: f32, near: f32, far: f32) BonesMat4 {
    // glm::orthoZO (RH, depth 0..1), as used by the engine camera.
    var r = bones_mat4_identity();
    r.m[0] = 2.0 / (right - left);
    r.m[5] = 2.0 / (top - bottom);
    r.m[10] = -1.0 / (far - near);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -near / (far - near);
    return r;
}

pub export fn bones_mat4_look_at(eye: BonesVec3, center: BonesVec3, up: BonesVec3) BonesMat4 {
    // glm::lookAt (right-handed).
    const f = vec3Normalized(bones_vec3_sub(center, eye));
    const s = vec3Normalized(vec3Cross(f, up));
    const u = vec3Cross(s, f);

    var r = bones_mat4_identity();
    r.m[0] = s.x;
    r.m[4] = s.y;
    r.m[8] = s.z;
    r.m[1] = u.x;
    r.m[5] = u.y;
    r.m[9] = u.z;
    r.m[2] = -f.x;
    r.m[6] = -f.y;
    r.m[10] = -f.z;
    r.m[12] = -vec3Dot(s, eye);
    r.m[13] = -vec3Dot(u, eye);
    r.m[14] = vec3Dot(f, eye);
    return r;
}

pub export fn bones_mat4_transform_point(m: BonesMat4, p: BonesVec3) BonesVec3 {
    return .{
        .x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12],
        .y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
        .z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14],
    };
}

pub export fn bones_mat4_transform_direction(m: BonesMat4, v: BonesVec3) BonesVec3 {
    return .{
        .x = m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z,
        .y = m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z,
        .z = m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z,
    };
}

// --------------------------------------------------------------- tests ===

const testing = std.testing;

fn expectVec2(expected: BonesVec2, actual: BonesVec2, tol: f32) !void {
    try testing.expectApproxEqAbs(expected.x, actual.x, tol);
    try testing.expectApproxEqAbs(expected.y, actual.y, tol);
}
fn expectVec3(expected: BonesVec3, actual: BonesVec3, tol: f32) !void {
    try testing.expectApproxEqAbs(expected.x, actual.x, tol);
    try testing.expectApproxEqAbs(expected.y, actual.y, tol);
    try testing.expectApproxEqAbs(expected.z, actual.z, tol);
}
fn expectVec4(expected: BonesVec4, actual: BonesVec4, tol: f32) !void {
    try testing.expectApproxEqAbs(expected.x, actual.x, tol);
    try testing.expectApproxEqAbs(expected.y, actual.y, tol);
    try testing.expectApproxEqAbs(expected.z, actual.z, tol);
    try testing.expectApproxEqAbs(expected.w, actual.w, tol);
}
fn expectQuat(expected: BonesQuat, actual: BonesQuat, tol: f32) !void {
    try testing.expectApproxEqAbs(expected.x, actual.x, tol);
    try testing.expectApproxEqAbs(expected.y, actual.y, tol);
    try testing.expectApproxEqAbs(expected.z, actual.z, tol);
    try testing.expectApproxEqAbs(expected.w, actual.w, tol);
}
fn expectMat4(expected: BonesMat4, actual: BonesMat4, tol: f32) !void {
    for (expected.m, actual.m) |e, a| try testing.expectApproxEqAbs(e, a, tol);
}

test "vector basics and normalization" {
    const a = bones_vec3_make(3, 4, 0);
    try testing.expectApproxEqAbs(@as(f32, 5), bones_vec3_magnitude(a), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 25), bones_vec3_squared_magnitude(a), 1e-6);
    try expectVec3(bones_vec3_make(0.6, 0.8, 0), bones_vec3_normalized(a), 1e-6);
    // A zero vector stays zero.
    try expectVec3(bones_vec3_make(0, 0, 0), bones_vec3_normalized(bones_vec3_make(0, 0, 0)), 0);
    try expectVec2(bones_vec2_make(0, 0), bones_vec2_normalized(bones_vec2_make(0, 0)), 0);
    try expectVec4(bones_vec4_make(0, 0, 0, 0), bones_vec4_normalized(bones_vec4_make(0, 0, 0, 0)), 0);

    // Cross product is right-handed: x cross y = z.
    try expectVec3(bones_vec3_make(0, 0, 1), bones_vec3_cross(bones_vec3_make(1, 0, 0), bones_vec3_make(0, 1, 0)), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0), bones_vec3_dot(bones_vec3_make(1, 0, 0), bones_vec3_make(0, 1, 0)), 1e-6);

    try expectVec2(bones_vec2_make(2, 4), bones_vec2_lerp(bones_vec2_make(0, 0), bones_vec2_make(4, 8), 0.5), 1e-6);
    try expectVec4(bones_vec4_make(1, 2, 3, 4), bones_vec4_lerp(bones_vec4_make(0, 0, 0, 0), bones_vec4_make(2, 4, 6, 8), 0.5), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 5), bones_vec2_distance(bones_vec2_make(0, 0), bones_vec2_make(3, 4)), 1e-6);
}

test "vector2int matches integer semantics" {
    const a = bones_vec2_int_make(3, 4);
    try testing.expectApproxEqAbs(@as(f32, 5), bones_vec2_int_magnitude(a), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 25), bones_vec2_int_squared_magnitude(a), 1e-6);
    // The C++ operators truncate to int: (int)(3 * 0.5) == 1.
    try expectVec2(bones_vec2_make(1, 2), bones_vec2(bones_vec2_int_mul_scalar(a, 0.5)), 1e-6);
    try testing.expectEqual(@as(c_int, 4), bones_vec2_int_max(a));
    try testing.expectEqual(@as(c_int, 3), bones_vec2_int_min(a));
}

fn bones_vec2(v: BonesVec2Int) BonesVec2 {
    return .{ .x = @floatFromInt(v.x), .y = @floatFromInt(v.y) };
}

test "vec3 look_at matches the C++ formula" {
    const from = bones_vec3_make(0, 0, 0);
    const to = bones_vec3_make(0, 0, 10);
    const r = bones_vec3_look_at(from, to);
    try testing.expectApproxEqAbs(@as(f32, 0), r.x, 1e-5);
    try testing.expectApproxEqAbs(@as(f32, 0), r.y, 1e-5);
    try testing.expectApproxEqAbs(@as(f32, 0), r.z, 1e-5);
}

test "quaternion conventions match the engine" {
    // identity
    try expectQuat(.{ .x = 0, .y = 0, .z = 0, .w = 1 }, bones_quat_identity(), 1e-6);

    // make normalizes
    try expectQuat(bones_quat_make(0, 0, 0, 5), .{ .x = 0, .y = 0, .z = 0, .w = 1 }, 1e-6);

    // 90 degrees around z
    const qz = bones_quat_angle_axis(90, bones_vec3_make(0, 0, 1));
    const s45 = std.math.sqrt(@as(f32, 0.5));
    try expectQuat(.{ .x = 0, .y = 0, .z = s45, .w = s45 }, qz, 1e-6);

    // rotating x by 90 around z gives y
    try expectVec3(bones_vec3_make(0, 1, 0), bones_quat_rotate_vec3(qz, bones_vec3_make(1, 0, 0)), 1e-6);

    // mul composes: q * q for 90 around z is 180 around z
    const q180 = bones_quat_mul(qz, qz);
    try expectQuat(.{ .x = 0, .y = 0, .z = 1, .w = 0 }, q180, 1e-6);

    // inverse
    try expectQuat(.{ .x = 0, .y = 0, .z = -s45, .w = s45 }, bones_quat_inverse(qz), 1e-6);

    // euler <-> quat round trip
    const q = bones_quat_euler(10, 20, 30);
    try expectVec3(bones_vec3_make(10, 20, 30), bones_quat_to_euler(q), 1e-4);

    // lerp at the endpoints
    try expectQuat(qz, bones_quat_lerp(qz, q180, 0), 1e-6);
    try expectQuat(q180, bones_quat_lerp(qz, q180, 1), 1e-6);

    // forward/up/right of identity
    try expectVec3(bones_vec3_make(0, 0, 1), bones_quat_forward(bones_quat_identity()), 1e-6);
    try expectVec3(bones_vec3_make(0, 1, 0), bones_quat_up(bones_quat_identity()), 1e-6);
    try expectVec3(bones_vec3_make(1, 0, 0), bones_quat_right(bones_quat_identity()), 1e-6);
}

test "math helpers" {
    try testing.expectApproxEqAbs(@as(f32, 5), bones_math_lerp(0, 10, 0.5), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, -1), bones_math_clamp(-3, -1, 2), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 2), bones_math_clamp(7, -1, 2), 1e-6);
}

test "matrix identity, multiply and inverse" {
    const id = bones_mat4_identity();
    const t = bones_mat4_translate(id, bones_vec3_make(1, 2, 3));
    try expectMat4(t, bones_mat4_multiply(id, t), 1e-6);
    try expectMat4(id, bones_mat4_multiply(t, bones_mat4_inverse(t)), 1e-5);

    const s = bones_mat4_scale(id, bones_vec3_make(2, 3, 4));
    const ts = bones_mat4_multiply(t, s);
    try expectMat4(ts, bones_mat4_multiply(t, s), 0);
    // Translation is applied after scale.
    try expectVec3(bones_vec3_make(3, 8, 15), bones_mat4_transform_point(ts, bones_vec3_make(1, 2, 3)), 1e-5);
    try expectVec3(bones_vec3_make(2, 6, 12), bones_mat4_transform_direction(ts, bones_vec3_make(1, 2, 3)), 1e-5);

    // transpose twice is the identity operation
    try expectMat4(ts, bones_mat4_transpose(bones_mat4_transpose(ts)), 0);
}

test "quaternion <-> matrix round trip" {
    const q = bones_quat_euler(12, -34, 56);
    const m = bones_mat4_from_quat(q);
    const back = bones_mat4_to_quat(m);
    // q and -q are the same rotation.
    const same = (q.x * back.x + q.y * back.y + q.z * back.z + q.w * back.w) > 0;
    try expectQuat(q, if (same) back else .{ .x = -back.x, .y = -back.y, .z = -back.z, .w = -back.w }, 1e-5);

    // Rotating a vector through the matrix matches the quaternion path.
    const v = bones_vec3_make(0.3, -0.7, 1.1);
    try expectVec3(bones_quat_rotate_vec3(q, v), bones_mat4_transform_direction(m, v), 1e-5);
}

test "projection conventions (depth ranges and handedness)" {
    const near: f32 = 0.1;
    const far: f32 = 100;
    const aspect: f32 = 16.0 / 9.0;
    const fovy = 60.0 * PI / 180.0;

    // RH, -1..1: the near plane maps to z = -1 and the far plane to z = +1
    // after the perspective divide by w.
    const p = bones_mat4_perspective(fovy, aspect, near, far);
    try testing.expectApproxEqAbs(@as(f32, -1), projectZ(p, bones_vec3_make(0, 0, -near)), 1e-4);
    try testing.expectApproxEqAbs(@as(f32, 1), projectZ(p, bones_vec3_make(0, 0, -far)), 1e-4);

    // RH, 0..1 (Vulkan).
    const pz = bones_mat4_perspective_zo(fovy, aspect, near, far);
    try testing.expectApproxEqAbs(@as(f32, 0), projectZ(pz, bones_vec3_make(0, 0, -near)), 1e-4);
    try testing.expectApproxEqAbs(@as(f32, 1), projectZ(pz, bones_vec3_make(0, 0, -far)), 1e-4);

    const o = bones_mat4_ortho(-2, 2, -1, 1, near, far);
    const on = bones_mat4_transform_point(o, bones_vec3_make(0, 0, -near));
    const of = bones_mat4_transform_point(o, bones_vec3_make(0, 0, -far));
    try testing.expectApproxEqAbs(@as(f32, -1), on.z, 1e-5);
    try testing.expectApproxEqAbs(@as(f32, 1), of.z, 1e-5);

    const oz = bones_mat4_ortho_zo(-2, 2, -1, 1, near, far);
    const ozn = bones_mat4_transform_point(oz, bones_vec3_make(0, 0, -near));
    const ozf = bones_mat4_transform_point(oz, bones_vec3_make(0, 0, -far));
    try testing.expectApproxEqAbs(@as(f32, 0), ozn.z, 1e-5);
    try testing.expectApproxEqAbs(@as(f32, 1), ozf.z, 1e-5);

    // lookAt puts the eye at the origin and looks down -z.
    const eye = bones_vec3_make(3, 4, 5);
    const center = bones_vec3_make(3, 4, 0);
    const view = bones_mat4_look_at(eye, center, bones_vec3_make(0, 1, 0));
    try expectVec3(bones_vec3_make(0, 0, 0), bones_mat4_transform_point(view, eye), 1e-5);
    const c = bones_mat4_transform_point(view, center);
    try testing.expect(c.z < 0);
    try testing.expectApproxEqAbs(@as(f32, 0), c.x, 1e-5);
    try testing.expectApproxEqAbs(@as(f32, 0), c.y, 1e-5);
}

// Clip-space z after the perspective divide by w.
fn projectZ(m: BonesMat4, p: BonesVec3) f32 {
    const x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12];
    _ = x;
    const y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13];
    _ = y;
    const z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14];
    const w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    return z / w;
}

test "rotation helper matches quaternion rotation" {
    const angle = 0.7;
    // A unit axis: Quaternion::AngleAxis normalizes after scaling by sin, so a
    // non-unit axis changes the effective angle (a C++ quirk kept by the port).
    const axis = bones_vec3_normalized(bones_vec3_make(0.2, 0.5, -0.8));
    const m = bones_mat4_rotate(bones_mat4_identity(), angle, axis);
    const q = bones_quat_angle_axis(angle * 180.0 / PI, axis);
    const v = bones_vec3_make(1, 2, 3);
    try expectVec3(bones_quat_rotate_vec3(q, v), bones_mat4_transform_direction(m, v), 1e-5);
}

test "golden values generated from the C++ implementation" {
    try @import("math_golden.zig").run(@This());
}

test "C ABI layout" {
    try testing.expectEqual(@as(usize, 8), @sizeOf(BonesVec2));
    try testing.expectEqual(@as(usize, 8), @sizeOf(BonesVec2Int));
    try testing.expectEqual(@as(usize, 12), @sizeOf(BonesVec3));
    try testing.expectEqual(@as(usize, 16), @sizeOf(BonesVec4));
    try testing.expectEqual(@as(usize, 16), @sizeOf(BonesQuat));
    try testing.expectEqual(@as(usize, 64), @sizeOf(BonesMat4));
    try testing.expectEqual(@as(usize, 4), @alignOf(BonesMat4));
}
