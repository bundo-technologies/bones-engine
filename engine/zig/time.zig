// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig time core for Bones Engine, with the flat C ABI declared in time.h.
//!
//! This is a behaviour-preserving port of engine/src/engine/time: the Time
//! class keeps its scaled/unscaled accumulators and its 0.2 s per-frame clamp,
//! and DateTime keeps its field layout and its "hour:minute:second
//! day/month/year" representation.
//!
//! The wall clock is still read by the C++ shell with std::chrono / localtime,
//! because the Zig standard library clock changed in the new Io API and the
//! engine only needs a monotonic nanosecond timestamp. The shell passes the
//! timestamp (or the broken-down calendar fields) in; everything that turns it
//! into engine state happens here.

const std = @import("std");

// ------------------------------------------------------------------ types

/// Same field order as the C++ DateTime class.
pub const BzDateTime = extern struct {
    second: u32,
    minute: u32,
    hour: u32,
    day: u32,
    month: u32,
    year: u32,
};

// ------------------------------------------------------------- Time state

var s_time_scale: f32 = 1.0;
var s_time: f32 = 0.0;
var s_delta_time: f32 = 0.0;
var s_unscaled_time: f32 = 0.0;
var s_unscaled_delta_time: f32 = 0.0;
var s_last_ns: u64 = 0;

const max_delta_time: f32 = 0.2;

pub export fn bz_time_init() void {
    s_time_scale = 1.0;
    bz_time_reset(0);
}

/// Mirrors Time::Reset: resets the accumulated time and the clock reference,
/// but leaves the last delta times untouched (like the C++ original).
pub export fn bz_time_reset(now_ns: u64) void {
    s_last_ns = now_ns;
    s_time = 0.0;
    s_unscaled_time = 0.0;
}

/// Mirrors Time::UpdateTime. now_ns is a monotonic timestamp in nanoseconds;
/// the elapsed time is (now_ns - last) / 1e9 seconds.
pub export fn bz_time_update(now_ns: u64) void {
    const elapsed_ns = now_ns -% s_last_ns;
    s_last_ns = now_ns;

    const temp_delta_time: f32 = @as(f32, @floatFromInt(elapsed_ns)) / 1_000_000_000.0;
    s_delta_time = temp_delta_time * s_time_scale;
    s_unscaled_delta_time = temp_delta_time;

    if (s_delta_time >= max_delta_time) {
        s_delta_time = max_delta_time;
    }
    if (s_unscaled_delta_time >= max_delta_time) {
        s_unscaled_delta_time = max_delta_time;
    }

    s_time += s_delta_time;
    s_unscaled_time += s_unscaled_delta_time;
}

pub export fn bz_time_set_scale(time_scale: f32) void {
    s_time_scale = if (time_scale < 0.0) 0.0 else time_scale;
}

pub export fn bz_time_get_time() f32 {
    return s_time;
}

pub export fn bz_time_get_unscaled_time() f32 {
    return s_unscaled_time;
}

pub export fn bz_time_get_delta_time() f32 {
    return s_delta_time;
}

pub export fn bz_time_get_unscaled_delta_time() f32 {
    return s_unscaled_delta_time;
}

pub export fn bz_time_get_time_scale() f32 {
    return s_time_scale;
}

// ---------------------------------------------------------------- DateTime

/// Build a DateTime from broken-down calendar fields, applying the same
/// adjustments as the C++ GetNow: tm_mon is 0-based and tm_year counts from
/// 1900.
pub export fn bz_date_time_from_tm(second: u32, minute: u32, hour: u32, month_day: u32, month: u32, year: u32) BzDateTime {
    return .{
        .second = second,
        .minute = minute,
        .hour = hour,
        .day = month_day,
        .month = month + 1,
        .year = year + 1900,
    };
}

/// Mirrors DateTime::ToString. Writes into out and returns the number of
/// bytes written, or 0 when the buffer is too small.
pub export fn bz_date_time_to_string(date_time: *const BzDateTime, out: [*]u8, out_len: usize) usize {
    const written = std.fmt.bufPrint(out[0..out_len], "{d}:{d}:{d} {d}/{d}/{d}", .{
        date_time.hour,
        date_time.minute,
        date_time.second,
        date_time.day,
        date_time.month,
        date_time.year,
    }) catch return 0;
    return written.len;
}

fn parseU32(text: []const u8, position: *usize) ?u32 {
    const start = position.*;
    var end = start;
    while (end < text.len and text[end] >= '0' and text[end] <= '9') : (end += 1) {}
    if (end == start) return null;
    const value = std.fmt.parseInt(u32, text[start..end], 10) catch return null;
    position.* = end;
    return value;
}

fn expectChar(text: []const u8, position: *usize, expected: u8) bool {
    if (position.* < text.len and text[position.*] == expected) {
        position.* += 1;
        return true;
    }
    return false;
}

/// Inverse of bz_date_time_to_string. Returns true on success.
pub export fn bz_date_time_parse(text: [*]const u8, len: usize, out: *BzDateTime) bool {
    const slice = text[0..len];
    var position: usize = 0;

    const hour = parseU32(slice, &position) orelse return false;
    if (!expectChar(slice, &position, ':')) return false;
    const minute = parseU32(slice, &position) orelse return false;
    if (!expectChar(slice, &position, ':')) return false;
    const second = parseU32(slice, &position) orelse return false;
    if (!expectChar(slice, &position, ' ')) return false;
    const day = parseU32(slice, &position) orelse return false;
    if (!expectChar(slice, &position, '/')) return false;
    const month = parseU32(slice, &position) orelse return false;
    if (!expectChar(slice, &position, '/')) return false;
    const year = parseU32(slice, &position) orelse return false;
    if (position != len) return false;

    out.* = .{
        .second = second,
        .minute = minute,
        .hour = hour,
        .day = day,
        .month = month,
        .year = year,
    };
    return true;
}

// ------------------------------------------------------------------ tests

const testing = std.testing;

fn resetTime() void {
    bz_time_set_scale(1.0);
    bz_time_reset(0);
    // Clear the last delta times through an empty update.
    bz_time_update(0);
    bz_time_reset(0);
}

test "time scale is clamped to zero" {
    bz_time_set_scale(-3.0);
    try testing.expectEqual(@as(f32, 0.0), bz_time_get_time_scale());
    bz_time_set_scale(2.5);
    try testing.expectEqual(@as(f32, 2.5), bz_time_get_time_scale());
    resetTime();
}

test "time accumulates scaled and unscaled deltas" {
    resetTime();
    bz_time_set_scale(2.0);
    bz_time_update(100_000_000); // 0.1 s
    try testing.expectApproxEqAbs(@as(f32, 0.1), bz_time_get_unscaled_delta_time(), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.2), bz_time_get_delta_time(), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.1), bz_time_get_unscaled_time(), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.2), bz_time_get_time(), 1e-6);
    resetTime();
}

test "time delta is clamped to 0.2 s" {
    resetTime();
    bz_time_update(500_000_000); // 0.5 s
    try testing.expectApproxEqAbs(@as(f32, 0.2), bz_time_get_delta_time(), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.2), bz_time_get_unscaled_delta_time(), 1e-6);
    try testing.expectApproxEqAbs(@as(f32, 0.2), bz_time_get_time(), 1e-6);
    resetTime();
}

test "date time layout matches the C struct" {
    try testing.expectEqual(@as(usize, 24), @sizeOf(BzDateTime));
    try testing.expectEqual(@as(usize, 0), @offsetOf(BzDateTime, "second"));
    try testing.expectEqual(@as(usize, 4), @offsetOf(BzDateTime, "minute"));
    try testing.expectEqual(@as(usize, 8), @offsetOf(BzDateTime, "hour"));
    try testing.expectEqual(@as(usize, 12), @offsetOf(BzDateTime, "day"));
    try testing.expectEqual(@as(usize, 16), @offsetOf(BzDateTime, "month"));
    try testing.expectEqual(@as(usize, 20), @offsetOf(BzDateTime, "year"));
}

test "date time field conversion" {    const dt = bz_date_time_from_tm(1, 2, 3, 4, 5, 124);
    try testing.expectEqual(@as(u32, 1), dt.second);
    try testing.expectEqual(@as(u32, 2), dt.minute);
    try testing.expectEqual(@as(u32, 3), dt.hour);
    try testing.expectEqual(@as(u32, 4), dt.day);
    try testing.expectEqual(@as(u32, 6), dt.month);
    try testing.expectEqual(@as(u32, 2024), dt.year);
}

test "date time formatting" {
    var buffer: [64]u8 = undefined;
    const dt = BzDateTime{ .second = 7, .minute = 5, .hour = 13, .day = 9, .month = 2, .year = 2021 };
    const len = bz_date_time_to_string(&dt, &buffer, buffer.len);
    try testing.expectEqualStrings("13:5:7 9/2/2021", buffer[0..len]);
}

test "date time formatting reports a too small buffer" {
    var small: [4]u8 = undefined;
    const dt = BzDateTime{ .second = 7, .minute = 5, .hour = 13, .day = 9, .month = 2, .year = 2021 };
    try testing.expectEqual(@as(usize, 0), bz_date_time_to_string(&dt, &small, small.len));
}

test "date time parse round trips" {
    const text = "13:5:7 9/2/2021";
    var dt: BzDateTime = undefined;
    try testing.expect(bz_date_time_parse(text.ptr, text.len, &dt));
    try testing.expectEqual(@as(u32, 13), dt.hour);
    try testing.expectEqual(@as(u32, 5), dt.minute);
    try testing.expectEqual(@as(u32, 7), dt.second);
    try testing.expectEqual(@as(u32, 9), dt.day);
    try testing.expectEqual(@as(u32, 2), dt.month);
    try testing.expectEqual(@as(u32, 2021), dt.year);

    var buffer: [64]u8 = undefined;
    const len = bz_date_time_to_string(&dt, &buffer, buffer.len);
    try testing.expectEqualStrings(text, buffer[0..len]);
}

test "date time parse rejects malformed input" {
    var dt: BzDateTime = undefined;
    try testing.expect(!bz_date_time_parse("13:5:7 9/2", 10, &dt));
    try testing.expect(!bz_date_time_parse("13-5-7 9/2/2021", 15, &dt));
    try testing.expect(!bz_date_time_parse("13:5:7 9/2/2021x", 16, &dt));
}
