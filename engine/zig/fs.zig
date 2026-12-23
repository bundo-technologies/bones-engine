// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine
//
// Zig file system core exposed to the C++ engine through the C ABI declared in
// fs.h. The C++ File / FileSystem / Directory classes keep their public
// behaviour and delegate the low level operations here when BONES_ZIG_FS is
// defined (strangler migration).
//
// The implementation uses std.Io (which maps to std.posix on POSIX and to
// std.os.windows on Windows) so the same code compiles for both systems. The
// only platform-specific parts are the path separator and the in-place
// separator conversion, selected at comptime.

const std = @import("std");
const builtin = @import("builtin");

const is_windows = builtin.os.tag == .windows;

pub const INVALID_HANDLE: u32 = 0xFFFF_FFFF;

const COPY_SUCCESS: c_int = 0;
const COPY_ALREADY_EXISTS: c_int = 2;

const file_slot_count = 256;
const dir_slot_count = 32;
const index_mask: u32 = 0xFFFF;

/// The engine passes no Io instance through the C ABI, so the core uses the
/// global single threaded instance. Every operation used here is a plain
/// blocking syscall wrapper; concurrency is only needed for async operations,
/// which this core never starts.
fn io() std.Io {
    return std.Io.Threaded.global_single_threaded.io();
}

const FileSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    file: std.Io.File = undefined,
    position: u64 = 0,
};

const DirSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    dir: std.Io.Dir = undefined,
    iterator: std.Io.Dir.Iterator = undefined,
};

var mutex: std.Io.Mutex = .init;
var file_slots: [file_slot_count]FileSlot = @splat(.{});
var dir_slots: [dir_slot_count]DirSlot = @splat(.{});
var file_next: usize = 0;
var dir_next: usize = 0;

fn makeHandle(index: usize, generation: u16) u32 {
    return (@as(u32, generation) << 16) | @as(u32, @intCast(index));
}

fn handleIndex(handle: u32) usize {
    return handle & index_mask;
}

fn handleGeneration(handle: u32) u16 {
    return @truncate(handle >> 16);
}

fn slice(pointer: [*]const u8, length: usize) []const u8 {
    return pointer[0..length];
}

fn mutableSlice(pointer: [*]u8, length: usize) []u8 {
    return pointer[0..length];
}

fn fileAlloc(file: std.Io.File) u32 {
    mutex.lockUncancelable(io());
    defer mutex.unlock(io());
    var offset: usize = 0;
    while (offset < file_slots.len) : (offset += 1) {
        const index = (file_next + offset) % file_slots.len;
        const slot = &file_slots[index];
        if (slot.used) continue;
        file_next = (index + 1) % file_slots.len;
        slot.used = true;
        slot.file = file;
        slot.position = 0;
        return makeHandle(index, slot.generation);
    }
    return INVALID_HANDLE;
}

fn fileGet(handle: u32) ?*FileSlot {
    const index = handleIndex(handle);
    if (index >= file_slots.len) return null;
    const slot = &file_slots[index];
    if (!slot.used or slot.generation != handleGeneration(handle)) return null;
    return slot;
}

fn dirAlloc(dir: std.Io.Dir) u32 {
    mutex.lockUncancelable(io());
    defer mutex.unlock(io());
    var offset: usize = 0;
    while (offset < dir_slots.len) : (offset += 1) {
        const index = (dir_next + offset) % dir_slots.len;
        const slot = &dir_slots[index];
        if (slot.used) continue;
        dir_next = (index + 1) % dir_slots.len;
        slot.used = true;
        slot.dir = dir;
        slot.iterator = dir.iterate();
        return makeHandle(index, slot.generation);
    }
    return INVALID_HANDLE;
}

fn dirGet(handle: u32) ?*DirSlot {
    const index = handleIndex(handle);
    if (index >= dir_slots.len) return null;
    const slot = &dir_slots[index];
    if (!slot.used or slot.generation != handleGeneration(handle)) return null;
    return slot;
}

fn exists(path: []const u8) bool {
    std.Io.Dir.cwd().access(io(), path, .{}) catch return false;
    return true;
}

fn openFile(path: []const u8, mode: c_int) !std.Io.File {
    const cwd = std.Io.Dir.cwd();
    switch (mode) {
        @backingInt(Mode.read) => return cwd.openFile(io(), path, .{ .mode = .read_only }),
        @backingInt(Mode.write_append), @backingInt(Mode.write_create) => {
            const file = cwd.createFile(io(), path, .{ .truncate = false }) catch |err| {
                if (mode == @backingInt(Mode.write_create))
                    return cwd.createFile(io(), path, .{ .truncate = true });
                return err;
            };
            return file;
        },
        else => return error.InvalidOpenMode,
    }
}

const Mode = enum(c_int) {
    read = 0,
    write_append = 1,
    write_create = 2,
};

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

export fn bz_file_open(path: [*]const u8, path_len: usize, mode: c_int) u32 {
    const file = openFile(slice(path, path_len), mode) catch return INVALID_HANDLE;
    const handle = fileAlloc(file);
    if (handle == INVALID_HANDLE) {
        file.close(io());
        return INVALID_HANDLE;
    }
    const slot = fileGet(handle).?;
    // Append/write handles start at the end like std::fstream with std::ios::app;
    // read handles start at the beginning.
    if (mode != @backingInt(Mode.read)) {
        slot.position = file.length(io()) catch 0;
    }
    return handle;
}

export fn bz_file_close(file: u32) void {
    const index = handleIndex(file);
    if (index >= file_slots.len) return;
    mutex.lockUncancelable(io());
    const slot = &file_slots[index];
    if (!slot.used or slot.generation != handleGeneration(file)) {
        mutex.unlock(io());
        return;
    }
    slot.used = false;
    slot.generation +%= 1;
    const handle = slot.file;
    slot.file = undefined;
    slot.position = 0;
    mutex.unlock(io());
    handle.close(io());
}

export fn bz_file_is_open(file: u32) c_int {
    return @intFromBool(fileGet(file) != null);
}

export fn bz_file_exists(path: [*]const u8, path_len: usize) c_int {
    return @intFromBool(exists(slice(path, path_len)));
}

export fn bz_file_size(path: [*]const u8, path_len: usize) i64 {
    const stat = std.Io.Dir.cwd().statFile(io(), slice(path, path_len), .{}) catch return -1;
    return @intCast(stat.size);
}

export fn bz_file_size_handle(file: u32) i64 {
    const slot = fileGet(file) orelse return -1;
    const length = slot.file.length(io()) catch return -1;
    return @intCast(length);
}

export fn bz_file_tell(file: u32) i64 {
    const slot = fileGet(file) orelse return -1;
    return @intCast(slot.position);
}

export fn bz_file_seek(file: u32, offset: i64, origin: c_int) c_int {
    const slot = fileGet(file) orelse return -1;
    const base: i64 = switch (origin) {
        @backingInt(Origin.set) => 0,
        @backingInt(Origin.current) => @intCast(slot.position),
        @backingInt(Origin.end) => @intCast(slot.file.length(io()) catch return -1),
        else => return -1,
    };
    const new_position = base + offset;
    if (new_position < 0) return -1;
    slot.position = @intCast(new_position);
    return 0;
}

const Origin = enum(c_int) {
    set = 0,
    current = 1,
    end = 2,
};

export fn bz_file_read(file: u32, buffer: [*]u8, size: usize) i64 {
    const slot = fileGet(file) orelse return -1;
    if (size == 0) return 0;
    const count = slot.file.readPositionalAll(io(), mutableSlice(buffer, size), slot.position) catch return -1;
    slot.position += count;
    return @intCast(count);
}

export fn bz_file_write(file: u32, data: [*]const u8, size: usize) i64 {
    const slot = fileGet(file) orelse return -1;
    if (size == 0) return 0;
    slot.file.writePositionalAll(io(), slice(data, size), slot.position) catch return -1;
    slot.position += size;
    return @intCast(size);
}

export fn bz_file_read_at(file: u32, offset: u64, buffer: [*]u8, size: usize) i64 {
    const slot = fileGet(file) orelse return -1;
    if (size == 0) return 0;
    const count = slot.file.readPositionalAll(io(), mutableSlice(buffer, size), offset) catch return -1;
    return @intCast(count);
}

export fn bz_file_truncate(file: u32, size: u64) c_int {
    const slot = fileGet(file) orelse return -1;
    slot.file.setLength(io(), size) catch return -1;
    if (slot.position > size) slot.position = size;
    return 0;
}

// ---------------------------------------------------------------------------
// Paths and directories
// ---------------------------------------------------------------------------

export fn bz_path_exists(path: [*]const u8, path_len: usize) c_int {
    return @intFromBool(exists(slice(path, path_len)));
}

export fn bz_dir_create(path: [*]const u8, path_len: usize) c_int {
    std.Io.Dir.cwd().createDirPath(io(), slice(path, path_len)) catch return 0;
    return 1;
}

export fn bz_path_delete(path: [*]const u8, path_len: usize) c_int {
    const cwd = std.Io.Dir.cwd();
    const target = slice(path, path_len);
    const stat = cwd.statFile(io(), target, .{}) catch return 0;
    if (stat.kind == .directory) {
        cwd.deleteTree(io(), target) catch return -1;
    } else {
        cwd.deleteFile(io(), target) catch return -1;
    }
    return 1;
}

export fn bz_path_rename(from: [*]const u8, from_len: usize, to: [*]const u8, to_len: usize, replace: c_int) c_int {
    const cwd = std.Io.Dir.cwd();
    const destination = slice(to, to_len);
    if (replace == 0 and exists(destination)) return 0;
    cwd.rename(slice(from, from_len), cwd, destination, io()) catch return 0;
    return 1;
}

export fn bz_path_copy(from: [*]const u8, from_len: usize, to: [*]const u8, to_len: usize, replace: c_int) c_int {
    const cwd = std.Io.Dir.cwd();
    const destination = slice(to, to_len);
    if (replace == 0 and exists(destination)) return 2; // already exists
    cwd.copyFile(slice(from, from_len), cwd, destination, io(), .{ .replace = replace != 0 }) catch return 1;
    return 0;
}

export fn bz_path_separator() u8 {
    return comptime if (is_windows) '\\' else '/';
}

export fn bz_path_to_basic(path: [*]u8, path_len: usize) usize {
    for (0..path_len) |index| {
        if (path[index] == '\\') path[index] = '/';
    }
    return path_len;
}

export fn bz_path_to_windows(path: [*]u8, path_len: usize) usize {
    for (0..path_len) |index| {
        if (path[index] == '/') path[index] = '\\';
    }
    return path_len;
}

export fn bz_dir_open(path: [*]const u8, path_len: usize) u32 {
    const dir = std.Io.Dir.cwd().openDir(io(), slice(path, path_len), .{ .iterate = true }) catch return INVALID_HANDLE;
    const handle = dirAlloc(dir);
    if (handle == INVALID_HANDLE) {
        dir.close(io());
        return INVALID_HANDLE;
    }
    return handle;
}

export fn bz_dir_next(dir: u32, name_buffer: [*]u8, name_capacity: usize, name_len: *usize, is_directory: *c_int) c_int {
    const slot = dirGet(dir) orelse return -1;
    const entry = slot.iterator.next(io()) catch return -1;
    const item = entry orelse return 0;
    if (item.name.len > name_capacity) return -2;
    @memcpy(name_buffer[0..item.name.len], item.name);
    name_len.* = item.name.len;
    var directory = item.kind == .directory;
    if (item.kind == .unknown or item.kind == .sym_link) {
        if (slot.dir.statFile(io(), item.name, .{})) |stat| {
            directory = stat.kind == .directory;
        } else |_| {}
    }
    is_directory.* = @intFromBool(directory);
    return 1;
}

export fn bz_dir_close(dir: u32) void {
    const index = handleIndex(dir);
    if (index >= dir_slots.len) return;
    mutex.lockUncancelable(io());
    const slot = &dir_slots[index];
    if (!slot.used or slot.generation != handleGeneration(dir)) {
        mutex.unlock(io());
        return;
    }
    slot.used = false;
    slot.generation +%= 1;
    const handle = slot.dir;
    slot.dir = undefined;
    slot.iterator = undefined;
    mutex.unlock(io());
    handle.close(io());
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

const testing = std.testing;

/// Build an absolute path inside the test temporary directory.
fn testPath(tmp: *std.testing.TmpDir, buffer: []u8, name: []const u8) []const u8 {
    var dir_buffer: [std.fs.max_path_bytes]u8 = undefined;
    const length = tmp.dir.realPath(io(), &dir_buffer) catch unreachable;
    return std.fmt.bufPrint(buffer, "{s}{c}{s}", .{ dir_buffer[0..length], std.fs.path.sep, name }) catch unreachable;
}

test "path separator conversion" {
    var basic = "a\\b\\c\\file.txt".*;
    _ = bz_path_to_basic(&basic, basic.len);
    try testing.expectEqualStrings("a/b/c/file.txt", &basic);

    var windows = "a/b/c/file.txt".*;
    _ = bz_path_to_windows(&windows, windows.len);
    try testing.expectEqualStrings("a\\b\\c\\file.txt", &windows);

    // Mixed separators and idempotence.
    var mixed = "/tmp\\some/dir\\file".*;
    _ = bz_path_to_basic(&mixed, mixed.len);
    try testing.expectEqualStrings("/tmp/some/dir/file", &mixed);
    _ = bz_path_to_basic(&mixed, mixed.len);
    try testing.expectEqualStrings("/tmp/some/dir/file", &mixed);

    // Compile-time platform check: the separator follows the target OS.
    const expected: u8 = comptime if (is_windows) '\\' else '/';
    try testing.expectEqual(expected, bz_path_separator());
}

test "file roundtrip, size, seek and tell" {
    var tmp = testing.tmpDir(.{});
    defer tmp.cleanup();

    var path_buffer: [std.fs.max_path_bytes]u8 = undefined;
    const path = testPath(&tmp, &path_buffer, "roundtrip.bin");

    const writer = bz_file_open(path.ptr, path.len, @backingInt(Mode.write_create));
    try testing.expect(writer != INVALID_HANDLE);
    try testing.expectEqual(@as(i64, 11), bz_file_write(writer, "hello world".ptr, 11));
    bz_file_close(writer);

    try testing.expectEqual(@as(c_int, 1), bz_file_exists(path.ptr, path.len));
    try testing.expectEqual(@as(i64, 11), bz_file_size(path.ptr, path.len));

    const reader = bz_file_open(path.ptr, path.len, @backingInt(Mode.read));
    try testing.expect(reader != INVALID_HANDLE);
    try testing.expectEqual(@as(i64, 11), bz_file_size_handle(reader));

    var buffer: [16]u8 = undefined;
    try testing.expectEqual(@as(i64, 5), bz_file_read(reader, &buffer, 5));
    try testing.expectEqualStrings("hello", buffer[0..5]);
    try testing.expectEqual(@as(i64, 5), bz_file_tell(reader));

    try testing.expectEqual(@as(c_int, 0), bz_file_seek(reader, -5, @backingInt(Origin.end)));
    try testing.expectEqual(@as(i64, 6), bz_file_tell(reader));
    try testing.expectEqual(@as(i64, 5), bz_file_read(reader, &buffer, 5));
    try testing.expectEqualStrings("world", buffer[0..5]);

    // Positional read does not move the cursor.
    try testing.expectEqual(@as(i64, 5), bz_file_read_at(reader, 0, &buffer, 5));
    try testing.expectEqualStrings("hello", buffer[0..5]);
    try testing.expectEqual(@as(i64, 11), bz_file_tell(reader));
    bz_file_close(reader);

    try testing.expectEqual(@as(c_int, 1), bz_path_delete(path.ptr, path.len));
    try testing.expectEqual(@as(c_int, 0), bz_file_exists(path.ptr, path.len));
}

test "append mode keeps existing data" {
    var tmp = testing.tmpDir(.{});
    defer tmp.cleanup();

    var path_buffer: [std.fs.max_path_bytes]u8 = undefined;
    const path = testPath(&tmp, &path_buffer, "append.txt");

    var file = bz_file_open(path.ptr, path.len, @backingInt(Mode.write_append));
    try testing.expect(file != INVALID_HANDLE);
    _ = bz_file_write(file, "abc".ptr, 3);
    bz_file_close(file);

    file = bz_file_open(path.ptr, path.len, @backingInt(Mode.write_append));
    try testing.expect(file != INVALID_HANDLE);
    // The handle starts at the end of the existing file.
    try testing.expectEqual(@as(i64, 3), bz_file_tell(file));
    _ = bz_file_write(file, "def".ptr, 3);
    bz_file_close(file);

    const reader = bz_file_open(path.ptr, path.len, @backingInt(Mode.read));
    var buffer: [8]u8 = undefined;
    const count = bz_file_read(reader, &buffer, buffer.len);
    try testing.expectEqual(@as(i64, 6), count);
    try testing.expectEqualStrings("abcdef", buffer[0..6]);
    bz_file_close(reader);
}

test "directory create, list and delete" {
    var tmp = testing.tmpDir(.{});
    defer tmp.cleanup();

    var buffer_a: [std.fs.max_path_bytes]u8 = undefined;
    var buffer_b: [std.fs.max_path_bytes]u8 = undefined;
    var buffer_c: [std.fs.max_path_bytes]u8 = undefined;
    const nested = testPath(&tmp, &buffer_a, "nested");
    const file_a = testPath(&tmp, &buffer_b, "nested/a.txt");
    const file_b = testPath(&tmp, &buffer_c, "nested/b.txt");

    try testing.expectEqual(@as(c_int, 1), bz_dir_create(nested.ptr, nested.len));
    // Creating an existing directory succeeds.
    try testing.expectEqual(@as(c_int, 1), bz_dir_create(nested.ptr, nested.len));

    var file = bz_file_open(file_a.ptr, file_a.len, @backingInt(Mode.write_create));
    _ = bz_file_write(file, "a".ptr, 1);
    bz_file_close(file);
    file = bz_file_open(file_b.ptr, file_b.len, @backingInt(Mode.write_create));
    _ = bz_file_write(file, "b".ptr, 1);
    bz_file_close(file);

    const dir = bz_dir_open(nested.ptr, nested.len);
    try testing.expect(dir != INVALID_HANDLE);
    var found_a = false;
    var found_b = false;
    var name_buffer: [512]u8 = undefined;
    var name_len: usize = 0;
    var is_directory: c_int = 0;
    while (true) {
        const result = bz_dir_next(dir, &name_buffer, name_buffer.len, &name_len, &is_directory);
        if (result == 0) break;
        try testing.expectEqual(@as(c_int, 1), result);
        try testing.expectEqual(@as(c_int, 0), is_directory);
        if (std.mem.eql(u8, name_buffer[0..name_len], "a.txt")) found_a = true;
        if (std.mem.eql(u8, name_buffer[0..name_len], "b.txt")) found_b = true;
    }
    bz_dir_close(dir);
    try testing.expect(found_a and found_b);

    try testing.expectEqual(@as(c_int, 1), bz_path_delete(nested.ptr, nested.len));
    try testing.expectEqual(@as(c_int, 0), bz_path_exists(nested.ptr, nested.len));
}

test "copy and rename" {
    var tmp = testing.tmpDir(.{});
    defer tmp.cleanup();

    var buffer_a: [std.fs.max_path_bytes]u8 = undefined;
    var buffer_b: [std.fs.max_path_bytes]u8 = undefined;
    var buffer_c: [std.fs.max_path_bytes]u8 = undefined;
    const source = testPath(&tmp, &buffer_a, "source.txt");
    const copied = testPath(&tmp, &buffer_b, "copied.txt");
    const renamed = testPath(&tmp, &buffer_c, "renamed.txt");

    const file = bz_file_open(source.ptr, source.len, @backingInt(Mode.write_create));
    _ = bz_file_write(file, "data".ptr, 4);
    bz_file_close(file);

    try testing.expectEqual(@as(c_int, COPY_SUCCESS), bz_path_copy(source.ptr, source.len, copied.ptr, copied.len, 0));
    // A second copy without replace reports the existing destination.
    try testing.expectEqual(@as(c_int, COPY_ALREADY_EXISTS), bz_path_copy(source.ptr, source.len, copied.ptr, copied.len, 0));
    try testing.expectEqual(@as(c_int, COPY_SUCCESS), bz_path_copy(source.ptr, source.len, copied.ptr, copied.len, 1));

    // Rename without replace fails when the destination exists.
    try testing.expectEqual(@as(c_int, 0), bz_path_rename(source.ptr, source.len, copied.ptr, copied.len, 0));
    try testing.expectEqual(@as(c_int, 1), bz_path_rename(copied.ptr, copied.len, renamed.ptr, renamed.len, 0));
    try testing.expectEqual(@as(c_int, 0), bz_path_exists(copied.ptr, copied.len));

    const reader = bz_file_open(renamed.ptr, renamed.len, @backingInt(Mode.read));
    var buffer: [8]u8 = undefined;
    const count = bz_file_read(reader, &buffer, buffer.len);
    bz_file_close(reader);
    try testing.expectEqual(@as(i64, 4), count);
    try testing.expectEqualStrings("data", buffer[0..4]);
}
