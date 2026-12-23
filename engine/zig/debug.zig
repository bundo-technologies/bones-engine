// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig debug core for Bones Engine, with the flat C ABI declared in debug.h.
//!
//! This is the leaf part of engine/src/engine/debug: the log levels and the
//! level filter, the message formatting (legacy "[ERROR] " / "[WARNING] "
//! prefixes and the ANSI colours), the bounded log history and the simple
//! performance counters.
//!
//! Everything that needs the engine or the platform stays in the C++ shell:
//! the console/socket/event plumbing of Debug, the crash handler (signals),
//! the profiler bookkeeping (maps, editor UI, binary save/load), the memory
//! trackers and the preprocessor macros (STACK_DEBUG_OBJECT, SCOPED_PROFILER).
//!
//! The C++ side owns the mutex. Nothing here is thread safe on its own: the
//! shell serialises calls exactly like it did around s_debugMessageHistory.

const std = @import("std");

// ------------------------------------------------------------------ types

/// Same order and values as the C++ DebugType and the public BonesLogLevel.
pub const Level = enum(c_int) {
    log = 0,
    warning = 1,
    err = 2, // "error" is a Zig keyword
};

// ------------------------------------------------------------------ config

/// Maximum number of entries kept by the history ring buffer.
pub const history_capacity: usize = 256;
/// Maximum number of bytes stored per history message (longer ones are cut).
pub const message_capacity: usize = 512;

// --------------------------------------------------------------- log state

var min_level: Level = .log;

fn levelFromInt(value: c_int) ?Level {
    if (value < 0 or value > 2) return null;
    return @enumFromInt(value);
}

export fn bz_debug_init() void {
    min_level = .log;
    history_start = 0;
    history_count = 0;
    perf_draw_call = 0;
    perf_draw_triangle = 0;
    perf_updated_material = 0;
    perf_last_draw_call = 0;
    perf_last_draw_triangle = 0;
}

export fn bz_debug_set_min_level(level: c_int) void {
    if (levelFromInt(level)) |value| min_level = value;
}

export fn bz_debug_min_level() c_int {
    return @intFromEnum(min_level);
}

export fn bz_debug_should_log(level: c_int) c_int {
    const value = levelFromInt(level) orelse return 0;
    return @intFromBool(@intFromEnum(value) >= @intFromEnum(min_level));
}

// -------------------------------------------------------------- formatting

fn prefixFor(level: Level) []const u8 {
    return switch (level) {
        .log => "",
        .warning => "[WARNING] ",
        .err => "[ERROR] ",
    };
}

fn colorFor(level: Level) []const u8 {
    return switch (level) {
        .log => "\x1b[37m",
        .warning => "\x1b[33m",
        .err => "\x1b[31m",
    };
}

/// The legacy code resets to white, not to the terminal default.
const reset_color = "\x1b[37m";

/// Number of bytes bz_debug_format writes for this message.
export fn bz_debug_format_length(level: c_int, text_len: usize, colored: c_int) usize {
    const value = levelFromInt(level) orelse return 0;
    var total = text_len + 1 + prefixFor(value).len;
    if (colored != 0) {
        total += colorFor(value).len;
        if (value != .log) total += reset_color.len;
    }
    return total;
}

/// Format a message exactly like Debug::Print / PrintWarning / PrintError.
/// Returns the number of bytes written, or 0 when out is too small.
export fn bz_debug_format(level: c_int, text: [*]const u8, text_len: usize, colored: c_int, out: [*]u8, out_len: usize) usize {
    const value = levelFromInt(level) orelse return 0;
    const needed = bz_debug_format_length(level, text_len, colored);
    if (out_len < needed) return 0;

    var position: usize = 0;
    if (colored != 0) {
        const color = colorFor(value);
        @memcpy(out[position .. position + color.len], color);
        position += color.len;
    }
    const prefix = prefixFor(value);
    @memcpy(out[position .. position + prefix.len], prefix);
    position += prefix.len;
    @memcpy(out[position .. position + text_len], text[0..text_len]);
    position += text_len;
    out[position] = '\n';
    position += 1;
    if (colored != 0 and value != .log) {
        @memcpy(out[position .. position + reset_color.len], reset_color);
        position += reset_color.len;
    }
    return position;
}

// --------------------------------------------------------- history (ring)

const HistoryEntry = struct {
    message: [message_capacity]u8 = undefined,
    message_len: usize = 0,
    level: Level = .log,
    count: u32 = 0,
};

var history: [history_capacity]HistoryEntry = @splat(.{});
var history_start: usize = 0;
var history_count: usize = 0;

fn historyEntryAt(index: usize) *HistoryEntry {
    return &history[(history_start + index) % history_capacity];
}

/// Add a message to the bounded history. An identical (level, message) pair
/// already in the ring only has its count incremented, like the legacy
/// std::vector implementation.
export fn bz_debug_history_add(level: c_int, message: [*]const u8, message_len: usize) void {
    const value = levelFromInt(level) orelse return;
    const text = message[0..message_len];

    var index: usize = 0;
    while (index < history_count) : (index += 1) {
        const entry = historyEntryAt(index);
        if (entry.level == value and entry.message_len == text.len and
            std.mem.eql(u8, entry.message[0..entry.message_len], text))
        {
            entry.count +|= 1;
            return;
        }
    }

    var target: *HistoryEntry = undefined;
    if (history_count < history_capacity) {
        target = historyEntryAt(history_count);
        history_count += 1;
    } else {
        target = &history[history_start];
        history_start = (history_start + 1) % history_capacity;
    }

    const copy_len = @min(text.len, message_capacity);
    target.* = .{ .message_len = copy_len, .level = value, .count = 1 };
    @memcpy(target.message[0..copy_len], text[0..copy_len]);
}

export fn bz_debug_history_clear() void {
    history_start = 0;
    history_count = 0;
}

export fn bz_debug_history_count() usize {
    return history_count;
}

/// Copy entry `index` (0 is the oldest live entry). Returns 1 when the entry
/// exists. The message is truncated to out_len and out_written gets its length.
export fn bz_debug_history_get(index: usize, out: [*]u8, out_len: usize, out_written: *usize, level: *c_int, count: *u32) c_int {
    if (index >= history_count) return 0;
    const entry = historyEntryAt(index);
    const copy_len = @min(entry.message_len, out_len);
    @memcpy(out[0..copy_len], entry.message[0..copy_len]);
    out_written.* = copy_len;
    level.* = @intFromEnum(entry.level);
    count.* = entry.count;
    return 1;
}

// ------------------------------------------------------------ file output

fn io() std.Io {
    return std.Io.Threaded.global_single_threaded.io();
}

var log_file: ?std.Io.File = null;
var log_position: u64 = 0;

/// Open (create or truncate) the log file. Returns 1 on success.
export fn bz_debug_open_log_file(path: [*]const u8, path_len: usize) c_int {
    bz_debug_close_log_file();
    const file = std.Io.Dir.cwd().createFile(io(), path[0..path_len], .{ .truncate = true }) catch return 0;
    log_file = file;
    log_position = 0;
    return 1;
}

/// Append text to the open log file. Returns the byte count, or -1.
export fn bz_debug_write_file(text: [*]const u8, text_len: usize) i64 {
    const file = log_file orelse return -1;
    if (text_len == 0) return 0;
    file.writePositionalAll(io(), text[0..text_len], log_position) catch return -1;
    log_position += text_len;
    return @intCast(text_len);
}

export fn bz_debug_close_log_file() void {
    if (log_file) |file| {
        file.close(io());
        log_file = null;
        log_position = 0;
    }
}

// ---------------------------------------------------- performance counters

var perf_draw_call: c_int = 0;
var perf_draw_triangle: c_int = 0;
var perf_updated_material: c_int = 0;
var perf_last_draw_call: c_int = 0;
var perf_last_draw_triangle: c_int = 0;

export fn bz_debug_perf_add_draw_call() void {
    perf_draw_call +%= 1;
}

export fn bz_debug_perf_add_draw_triangles(count: c_int) void {
    perf_draw_triangle +%= count;
}

export fn bz_debug_perf_add_material_update() void {
    perf_updated_material +%= 1;
}

export fn bz_debug_perf_draw_call_count() c_int {
    return perf_last_draw_call;
}

export fn bz_debug_perf_draw_triangles_count() c_int {
    return perf_last_draw_triangle;
}

export fn bz_debug_perf_updated_material_count() c_int {
    return perf_updated_material;
}

/// Mirrors the counter part of Performance::ResetCounters.
export fn bz_debug_perf_reset() void {
    perf_last_draw_call = perf_draw_call;
    perf_draw_call = 0;
    perf_last_draw_triangle = perf_draw_triangle;
    perf_draw_triangle = 0;
    perf_updated_material = 0;
}

// ------------------------------------------------------------------ tests

const testing = std.testing;

fn resetAll() void {
    bz_debug_init();
    bz_debug_close_log_file();
}

test "level filter lets the selected level and above through" {
    resetAll();
    try testing.expectEqual(@as(c_int, 1), bz_debug_should_log(0));
    try testing.expectEqual(@as(c_int, 1), bz_debug_should_log(2));

    bz_debug_set_min_level(1);
    try testing.expectEqual(@as(c_int, 0), bz_debug_should_log(0));
    try testing.expectEqual(@as(c_int, 1), bz_debug_should_log(1));
    try testing.expectEqual(@as(c_int, 1), bz_debug_should_log(2));

    // Out of range values are ignored instead of changing the filter.
    bz_debug_set_min_level(9);
    try testing.expectEqual(@as(c_int, 1), bz_debug_min_level());
    bz_debug_set_min_level(-1);
    try testing.expectEqual(@as(c_int, 1), bz_debug_min_level());
    resetAll();
}

test "plain formatting matches the legacy prefixes" {
    var buffer: [64]u8 = undefined;

    var length = bz_debug_format(0, "hello", 5, 0, &buffer, buffer.len);
    try testing.expectEqualStrings("hello\n", buffer[0..length]);

    length = bz_debug_format(1, "careful", 7, 0, &buffer, buffer.len);
    try testing.expectEqualStrings("[WARNING] careful\n", buffer[0..length]);

    length = bz_debug_format(2, "boom", 4, 0, &buffer, buffer.len);
    try testing.expectEqualStrings("[ERROR] boom\n", buffer[0..length]);

    try testing.expectEqual(@as(usize, 13), bz_debug_format_length(2, 4, 0));
}

test "coloured formatting matches the legacy ANSI sequences" {
    var buffer: [64]u8 = undefined;

    var length = bz_debug_format(0, "hello", 5, 1, &buffer, buffer.len);
    try testing.expectEqualStrings("\x1b[37mhello\n", buffer[0..length]);

    length = bz_debug_format(1, "careful", 7, 1, &buffer, buffer.len);
    try testing.expectEqualStrings("\x1b[33m[WARNING] careful\n\x1b[37m", buffer[0..length]);

    length = bz_debug_format(2, "boom", 4, 1, &buffer, buffer.len);
    try testing.expectEqualStrings("\x1b[31m[ERROR] boom\n\x1b[37m", buffer[0..length]);
}

test "formatting reports a too small buffer" {
    var small: [3]u8 = undefined;
    try testing.expectEqual(@as(usize, 0), bz_debug_format(2, "boom", 4, 0, &small, small.len));
    try testing.expectEqual(@as(usize, 0), bz_debug_format(7, "boom", 4, 0, &small, small.len));
}

test "history merges identical messages and keeps the level apart" {
    resetAll();
    bz_debug_history_add(0, "same", 4);
    bz_debug_history_add(0, "same", 4);
    bz_debug_history_add(2, "same", 4);
    try testing.expectEqual(@as(usize, 2), bz_debug_history_count());

    var out: [16]u8 = undefined;
    var written: usize = 0;
    var level: c_int = -1;
    var count: u32 = 0;
    try testing.expectEqual(@as(c_int, 1), bz_debug_history_get(0, &out, out.len, &written, &level, &count));
    try testing.expectEqualStrings("same", out[0..written]);
    try testing.expectEqual(@as(c_int, 0), level);
    try testing.expectEqual(@as(u32, 2), count);

    try testing.expectEqual(@as(c_int, 1), bz_debug_history_get(1, &out, out.len, &written, &level, &count));
    try testing.expectEqual(@as(c_int, 2), level);
    try testing.expectEqual(@as(u32, 1), count);

    try testing.expectEqual(@as(c_int, 0), bz_debug_history_get(2, &out, out.len, &written, &level, &count));
    resetAll();
}

test "history is a fixed ring buffer that drops the oldest entry" {
    resetAll();
    var index: usize = 0;
    while (index < history_capacity + 5) : (index += 1) {
        var scratch: [16]u8 = undefined;
        const message = std.fmt.bufPrint(&scratch, "m{d}", .{index}) catch unreachable;
        bz_debug_history_add(0, message.ptr, message.len);
    }
    try testing.expectEqual(history_capacity, bz_debug_history_count());

    var out: [16]u8 = undefined;
    var written: usize = 0;
    var level: c_int = 0;
    var count: u32 = 0;

    // The five oldest messages were overwritten.
    try testing.expectEqual(@as(c_int, 1), bz_debug_history_get(0, &out, out.len, &written, &level, &count));
    try testing.expectEqualStrings("m5", out[0..written]);

    try testing.expectEqual(@as(c_int, 1), bz_debug_history_get(history_capacity - 1, &out, out.len, &written, &level, &count));
    try testing.expectEqualStrings("m260", out[0..written]);
    resetAll();
}

test "history truncates a long message but still counts it" {
    resetAll();
    var long_message: [message_capacity + 10]u8 = @splat('x');
    bz_debug_history_add(1, &long_message, long_message.len);
    var out: [message_capacity]u8 = undefined;
    var written: usize = 0;
    var level: c_int = 0;
    var count: u32 = 0;
    try testing.expectEqual(@as(c_int, 1), bz_debug_history_get(0, &out, out.len, &written, &level, &count));
    try testing.expectEqual(message_capacity, written);
    resetAll();
}

test "performance counters mirror the C++ behaviour" {
    resetAll();
    bz_debug_perf_add_draw_call();
    bz_debug_perf_add_draw_call();
    bz_debug_perf_add_draw_triangles(6);
    bz_debug_perf_add_material_update();

    // Before a reset the getters still expose the previous frame.
    try testing.expectEqual(@as(c_int, 0), bz_debug_perf_draw_call_count());
    try testing.expectEqual(@as(c_int, 1), bz_debug_perf_updated_material_count());

    bz_debug_perf_reset();
    try testing.expectEqual(@as(c_int, 2), bz_debug_perf_draw_call_count());
    try testing.expectEqual(@as(c_int, 6), bz_debug_perf_draw_triangles_count());
    try testing.expectEqual(@as(c_int, 0), bz_debug_perf_updated_material_count());
    resetAll();
}

fn testPath(tmp: *std.testing.TmpDir, buffer: []u8, name: []const u8) []const u8 {
    var dir_buffer: [std.fs.max_path_bytes]u8 = undefined;
    const length = tmp.dir.realPath(io(), &dir_buffer) catch unreachable;
    return std.fmt.bufPrint(buffer, "{s}{c}{s}", .{ dir_buffer[0..length], std.fs.path.sep, name }) catch unreachable;
}

test "log file sink writes and reports a closed file" {
    resetAll();
    var tmp = testing.tmpDir(.{});
    defer tmp.cleanup();

    var path_buffer: [std.fs.max_path_bytes]u8 = undefined;
    const path = testPath(&tmp, &path_buffer, "debug.log");

    try testing.expectEqual(@as(c_int, 1), bz_debug_open_log_file(path.ptr, path.len));
    try testing.expectEqual(@as(i64, 5), bz_debug_write_file("hello", 5));
    try testing.expectEqual(@as(i64, 1), bz_debug_write_file("\n", 1));
    bz_debug_close_log_file();

    try testing.expectEqual(@as(i64, -1), bz_debug_write_file("x", 1));

    const file = std.Io.Dir.cwd().openFile(io(), path, .{ .mode = .read_only }) catch unreachable;
    defer file.close(io());
    var buffer: [16]u8 = undefined;
    const read = file.readPositionalAll(io(), &buffer, 0) catch unreachable;
    try testing.expectEqualStrings("hello\n", buffer[0..read]);
    resetAll();
}
