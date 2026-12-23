// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig tools core for Bones Engine, with the flat C ABI declared in tools.h.
//!
//! This is a behaviour-preserving port of the pure, leaf utilities of
//! engine/src/engine/tools: endian helpers, string helpers, the cubic Bezier
//! evaluation used by Spline, the FPS averaging/formatting used by FpsCounter
//! and the arithmetic helpers of InternalMath.
//!
//! Utilities that depend on the scene graph or the GPU (ShapeSpawner,
//! GameplayUtility, Spline's GameObject creation, FpsCounter's TextRenderer,
//! the profiler stack) stay in C++.

const std = @import("std");
const builtin = @import("builtin");

pub const PI: f32 = 3.14159265359;

// ------------------------------------------------------------------ types

pub const BzVec2 = extern struct { x: f32, y: f32 };
pub const BzVec3 = extern struct { x: f32, y: f32, z: f32 };

pub const BzStringSpan = extern struct {
    ptr: [*]const u8,
    len: usize,
};

// ------------------------------------------------------------------ endian

pub export fn bz_tools_is_big_endian() bool {
    const value: u32 = 0x01020304;
    const bytes: [4]u8 = @bitCast(value);
    return bytes[0] == 1;
}

/// Reverses the bytes of src into dst. Equivalent to the C++ SwapEndian
/// template for any trivially copyable type.
pub export fn bz_tools_swap_endian(src: ?*const anyopaque, dst: ?*anyopaque, size: usize) void {
    if (size == 0) return;
    const source = src orelse return;
    const dest = dst orelse return;
    const from: [*]const u8 = @ptrCast(source);
    const to: [*]u8 = @ptrCast(dest);
    var k: usize = 0;
    while (k < size) : (k += 1) {
        to[k] = from[size - k - 1];
    }
}

// ----------------------------------------------------------------- strings

pub export fn bz_tools_string_to_lower(buffer: [*]u8, len: usize) void {
    var i: usize = 0;
    while (i < len) : (i += 1) {
        buffer[i] = std.ascii.toLower(buffer[i]);
    }
}

pub export fn bz_tools_string_to_upper(buffer: [*]u8, len: usize) void {
    var i: usize = 0;
    while (i < len) : (i += 1) {
        buffer[i] = std.ascii.toUpper(buffer[i]);
    }
}

fn pushSpan(text: [*]const u8, offset: usize, len: usize, out: ?[*]BzStringSpan, out_cap: usize, count: usize) void {
    if (out) |dest| {
        if (count < out_cap) {
            dest[count] = .{ .ptr = text + offset, .len = len };
        }
    }
}

/// Splits text on delimiter, skipping empty parts (like StringUtils::Split).
/// Returns the total number of parts; writes up to out_cap spans into out.
pub export fn bz_tools_string_split(text: [*]const u8, text_len: usize, delimiter: u8, out: ?[*]BzStringSpan, out_cap: usize) usize {
    var count: usize = 0;
    var offset: usize = 0;
    var search: usize = 0;
    while (search < text_len) : (search += 1) {
        if (text[search] == delimiter) {
            const len = search - offset;
            if (len > 0) {
                pushSpan(text, offset, len, out, out_cap, count);
                count += 1;
            }
            offset = search + 1;
        }
    }
    const last_len = text_len - offset;
    if (last_len > 0) {
        pushSpan(text, offset, last_len, out, out_cap, count);
        count += 1;
    }
    return count;
}

/// Mirrors StringUtils::FindTag. Characters past text_len are treated as NUL,
/// like std::string::operator[] at the end of the string.
pub export fn bz_tools_find_tag(
    text: [*]const u8,
    text_len: usize,
    index: usize,
    text_size: usize,
    to_find: [*]const u8,
    to_find_len: usize,
    start_position: *usize,
    end_position: *usize,
) bool {
    var mismatch = false;
    var i: usize = 0;
    while (i < to_find_len) : (i += 1) {
        const at = index + i;
        const c: u8 = if (at < text_len) text[at] else 0;
        if (c != to_find[i]) {
            mismatch = true;
            break;
        }
    }
    if (mismatch) return false;

    start_position.* = index;
    var j = index + 1;
    while (j < text_size) : (j += 1) {
        if (j < text_len and text[j] == '}') {
            end_position.* = j + 2;
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------- curve

/// Cubic Bezier evaluation of one spline segment (mirrors the formula in
/// Spline::GetValueAt).
pub export fn bz_tools_curve_bezier(
    p0x: f32,
    p0y: f32,
    p0z: f32,
    p1x: f32,
    p1y: f32,
    p1z: f32,
    p2x: f32,
    p2y: f32,
    p2z: f32,
    p3x: f32,
    p3y: f32,
    p3z: f32,
    t: f32,
) BzVec3 {
    const inv = 1.0 - t;
    const pow1 = inv * inv * inv;
    const pow2 = inv * inv;
    const pow3 = t * t;
    const pow4 = t * t * t;

    return .{
        .x = pow1 * p0x + 3.0 * pow2 * t * p1x + 3.0 * inv * pow3 * p2x + pow4 * p3x,
        .y = pow1 * p0y + 3.0 * pow2 * t * p1y + 3.0 * inv * pow3 * p2y + pow4 * p3y,
        .z = pow1 * p0z + 3.0 * pow2 * t * p1z + 3.0 * inv * pow3 * p2z + pow4 * p3z,
    };
}

// --------------------------------------------------------------- fps counter

/// The averaging part of FpsCounter::Update.
pub export fn bz_tools_fps_accumulate(last_fps: *f32, update_counter: *f32, delta_time: f32) void {
    last_fps.* += 1.0 / delta_time;
    last_fps.* /= 2.0;
    update_counter.* -= delta_time;
}

/// The formatting part of FpsCounter::Update. Returns 0 when the text is not
/// due yet, otherwise writes the shortened number (the part after "FPS: ")
/// and returns its length.
pub export fn bz_tools_fps_display(
    last_fps: f32,
    update_counter: *f32,
    delta_time: f32,
    show_average: bool,
    out: [*]u8,
    out_len: usize,
) usize {
    if (update_counter.* > 0 and show_average) return 0;

    update_counter.* = 0.1;
    const value = if (show_average) last_fps else 1.0 / delta_time;

    var tmp: [64]u8 = undefined;
    const formatted = std.fmt.bufPrint(&tmp, "{d:.6}", .{value}) catch return 0;

    // std::to_string then substr(0, dot + 2); size_t(-1) + 2 wraps to 1 when
    // there is no dot ("inf", "nan", ...).
    const take = if (std.mem.indexOfScalar(u8, formatted, '.')) |dot| dot + 2 else 1;
    const len = @min(take, formatted.len);
    if (len > out_len) return 0;
    @memcpy(out[0..len], formatted[0..len]);
    return len;
}

// -------------------------------------------------------------- internal math

pub export fn bz_tools_multiply_matrices(
    a: [*]const f32,
    b: [*]const f32,
    result: [*]f32,
    rows_a: c_int,
    cols_a: c_int,
    rows_b: c_int,
    cols_b: c_int,
) void {
    if (cols_a != rows_b) return;
    if (rows_a <= 0 or cols_a <= 0 or cols_b <= 0) return;

    const ra: usize = @intCast(rows_a);
    const ca: usize = @intCast(cols_a);
    const cb: usize = @intCast(cols_b);

    var i: usize = 0;
    while (i < ra) : (i += 1) {
        var j: usize = 0;
        while (j < cb) : (j += 1) {
            var temp: f32 = 0;
            var k: usize = 0;
            while (k < ca) : (k += 1) {
                temp += a[i * ca + k] * b[k * cb + j];
            }
            result[i * cb + j] = temp;
        }
    }
}

pub export fn bz_tools_next_pow2(value: c_uint) c_uint {
    const v: u64 = value;
    var power: u64 = 1;
    while (power < v) power <<= 1;
    if (power > 0xFFFFFFFF) return 0;
    return @intCast(power);
}

pub export fn bz_tools_previous_pow2(value: c_uint) c_uint {
    const v: u64 = value;
    var power: u64 = 1;
    var last: u64 = power;
    while ((power << 1) <= v) {
        power <<= 1;
        last = power;
    }
    return @intCast(last);
}

pub export fn bz_tools_direction_3d(angle_a: f32, angle_b: f32) BzVec3 {
    const temp_s = angle_a / 180.0 * PI;
    const temp_t = (180.0 - angle_b) / 180.0 * PI;

    const cos_temp_t = @cos(temp_t);
    const cos_temp_s = @cos(temp_s);
    const sin_temp_s = @sin(temp_s);

    return .{
        .x = sin_temp_s * cos_temp_t,
        .y = -@sin(temp_t),
        .z = cos_temp_s * cos_temp_t,
    };
}

pub export fn bz_tools_direction_2d(angle: f32) BzVec2 {
    const temp_s = angle / 180.0 * PI;
    return .{
        .x = @cos(temp_s),
        .y = -@sin(temp_s),
    };
}

// ------------------------------------------------------------------ tests

const testing = std.testing;

test "types match the C ABI layout" {
    try testing.expectEqual(@as(usize, 8), @sizeOf(BzVec2));
    try testing.expectEqual(@as(usize, 12), @sizeOf(BzVec3));
    try testing.expectEqual(@as(usize, 0), @offsetOf(BzVec3, "x"));
    try testing.expectEqual(@as(usize, 4), @offsetOf(BzVec3, "y"));
    try testing.expectEqual(@as(usize, 8), @offsetOf(BzVec3, "z"));
    try testing.expectEqual(@as(usize, 2 * @sizeOf(usize)), @sizeOf(BzStringSpan));
}

test "endian detection matches the target" {
    const expected = builtin.target.cpu.arch.endian() == .big;
    try testing.expectEqual(expected, bz_tools_is_big_endian());
}

test "endian swap reverses bytes" {
    var source32: u32 = 0x01020304;
    var dest32: u32 = 0;
    bz_tools_swap_endian(&source32, &dest32, @sizeOf(u32));
    try testing.expectEqual(@as(u32, 0x04030201), dest32);

    var source16: u16 = 0xABCD;
    var dest16: u16 = 0;
    bz_tools_swap_endian(&source16, &dest16, @sizeOf(u16));
    try testing.expectEqual(@as(u16, 0xCDAB), dest16);

    // Swapping twice is the identity.
    var round: u32 = 0;
    bz_tools_swap_endian(&dest32, &round, @sizeOf(u32));
    try testing.expectEqual(@as(u32, 0x01020304), round);
}

test "string case conversion" {
    var buffer = [_]u8{ 'H', 'e', 'L', 'L', 'o', '1' };
    bz_tools_string_to_lower(&buffer, buffer.len);
    try testing.expectEqualStrings("hello1", &buffer);

    bz_tools_string_to_upper(&buffer, buffer.len);
    try testing.expectEqualStrings("HELLO1", &buffer);
}

test "string split skips empty parts" {
    const text = "a,b,,c,";
    const count = bz_tools_string_split(text.ptr, text.len, ',', null, 0);
    try testing.expectEqual(@as(usize, 3), count);

    var spans: [3]BzStringSpan = undefined;
    const written = bz_tools_string_split(text.ptr, text.len, ',', &spans, spans.len);
    try testing.expectEqual(@as(usize, 3), written);
    try testing.expectEqualStrings("a", spans[0].ptr[0..spans[0].len]);
    try testing.expectEqualStrings("b", spans[1].ptr[0..spans[1].len]);
    try testing.expectEqualStrings("c", spans[2].ptr[0..spans[2].len]);
}

test "string split of a single part" {
    const text = "hello";
    const count = bz_tools_string_split(text.ptr, text.len, ',', null, 0);
    try testing.expectEqual(@as(usize, 1), count);
}

test "find tag returns the tag bounds" {
    const text = "<tag>abc}rest";
    const tag = "<tag>";
    var start: usize = 0;
    var end: usize = 0;
    const found = bz_tools_find_tag(text.ptr, text.len, 0, text.len, tag.ptr, tag.len, &start, &end);
    try testing.expect(found);
    try testing.expectEqual(@as(usize, 0), start);
    try testing.expectEqual(@as(usize, 10), end);

    var s2: usize = 0;
    var e2: usize = 0;
    try testing.expect(!bz_tools_find_tag(text.ptr, text.len, 1, text.len, tag.ptr, tag.len, &s2, &e2));
}

test "curve bezier endpoints and midpoint" {
    const at0 = bz_tools_curve_bezier(0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 0, 0);
    try testing.expectApproxEqAbs(@as(f32, 0), at0.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0), at0.y, 1e-6);

    const at1 = bz_tools_curve_bezier(0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 0, 1);
    try testing.expectApproxEqAbs(@as(f32, 1), at1.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0), at1.y, 1e-6);

    const mid = bz_tools_curve_bezier(0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 0, 0.5);
    try testing.expectApproxEqAbs(@as(f32, 0.5), mid.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.75), mid.y, 1e-6);
}

test "fps counter averages and formats" {
    var last: f32 = 0;
    var counter: f32 = 0.1;
    var out: [64]u8 = undefined;

    bz_tools_fps_accumulate(&last, &counter, 0.1);
    try testing.expectApproxEqAbs(@as(f32, 5.0), last, 1e-6);
    var len = bz_tools_fps_display(last, &counter, 0.1, true, &out, out.len);
    try testing.expectEqualStrings("5.0", out[0..len]);
    try testing.expectApproxEqAbs(@as(f32, 0.1), counter, 1e-6);

    bz_tools_fps_accumulate(&last, &counter, 0.1);
    try testing.expectApproxEqAbs(@as(f32, 7.5), last, 1e-6);
    len = bz_tools_fps_display(last, &counter, 0.1, true, &out, out.len);
    try testing.expectEqualStrings("7.5", out[0..len]);
}

test "fps counter displays the instantaneous value without averaging" {
    const last: f32 = 0;
    var counter: f32 = 100.0;
    var out: [64]u8 = undefined;
    const len = bz_tools_fps_display(last, &counter, 0.05, false, &out, out.len);
    try testing.expectEqualStrings("20.0", out[0..len]);
    try testing.expectApproxEqAbs(@as(f32, 0.1), counter, 1e-6);
}

test "fps counter waits for the update delay" {
    const last: f32 = 5.0;
    var counter: f32 = 0.05;
    var out: [64]u8 = undefined;
    const len = bz_tools_fps_display(last, &counter, 0.1, true, &out, out.len);
    try testing.expectEqual(@as(usize, 0), len);
    try testing.expectApproxEqAbs(@as(f32, 0.05), counter, 1e-6);
}

test "next and previous power of two" {
    try testing.expectEqual(@as(c_uint, 256), bz_tools_next_pow2(140));
    try testing.expectEqual(@as(c_uint, 128), bz_tools_next_pow2(128));
    try testing.expectEqual(@as(c_uint, 1), bz_tools_next_pow2(0));
    try testing.expectEqual(@as(c_uint, 1), bz_tools_next_pow2(1));

    try testing.expectEqual(@as(c_uint, 128), bz_tools_previous_pow2(140));
    try testing.expectEqual(@as(c_uint, 128), bz_tools_previous_pow2(128));
    try testing.expectEqual(@as(c_uint, 1), bz_tools_previous_pow2(1));
    try testing.expectEqual(@as(c_uint, 1), bz_tools_previous_pow2(0));
}

test "multiply plain matrices" {
    const a = [_]f32{ 1, 2, 3, 4 };
    const b = [_]f32{ 5, 6, 7, 8 };
    var result: [4]f32 = undefined;
    bz_tools_multiply_matrices(&a, &b, &result, 2, 2, 2, 2);
    try testing.expectEqualSlices(f32, &[_]f32{ 19, 22, 43, 50 }, &result);
}

test "multiply matrices with mismatched sizes does nothing" {
    const a = [_]f32{ 1, 2, 3, 4 };
    const b = [_]f32{ 5, 6, 7, 8 };
    var result = [_]f32{ -1, -1, -1, -1 };
    bz_tools_multiply_matrices(&a, &b, &result, 2, 2, 3, 2);
    try testing.expectEqualSlices(f32, &[_]f32{ -1, -1, -1, -1 }, &result);
}

test "directions from angles" {
    const d2 = bz_tools_direction_2d(0);
    try testing.expectApproxEqAbs(@as(f32, 1), d2.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0), d2.y, 1e-6);

    const d2_90 = bz_tools_direction_2d(90);
    try testing.expectApproxEqAbs(@as(f32, 0), d2_90.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, -1), d2_90.y, 1e-6);

    const d3 = bz_tools_direction_3d(0, 90);
    try testing.expectApproxEqAbs(@as(f32, 0), d3.x, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, -1), d3.y, 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0), d3.z, 1e-6);
}
