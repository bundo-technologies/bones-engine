// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig scene bookkeeping core for Bones Engine, with the flat C ABI declared in
//! scene.h.
//!
//! This is the pure bookkeeping part of engine/src/engine/scene_management: the
//! registry of loaded scenes (id, name and registration order), the current and
//! start/next scene, lookups by id and name, the dirty flag and the scene-change
//! counter.
//!
//! Everything that needs the engine or the platform stays in the C++ shell:
//! reading/writing scene files, JSON parsing/creation, creating the real
//! GameObjects and components, dialogs, graphics/physics teardown and the
//! Event<> object. The C++ Scene keeps owning the std::shared_ptr lifetime and
//! stores the opaque handle returned here.
//!
//! Handles are opaque u32 values: the low 16 bits are a slot index and the high
//! 16 bits a generation. Unregistering bumps the generation, so an old handle is
//! rejected instead of resolving to the recycled slot. Handle 0 is invalid and
//! also means "no current/start scene".
//!
//! The table is fixed-size and allocation free (no allocator crosses the C ABI).
//! Like the C++ original it is not thread safe.

const std = @import("std");

const slot_count: usize = 4096;
const max_name_len: usize = 255;

const index_mask: u32 = 0xFFFF;

const SceneSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    id: u64 = 0,
    name_len: u16 = 0,
    name: [max_name_len]u8 = undefined,
};

var slots: [slot_count]SceneSlot = @splat(.{});

/// Registered scene handles, oldest registration first.
var order: [slot_count]u32 = @splat(0);
var order_count: usize = 0;

var current: u32 = 0;
var start: u32 = 0;
var dirty: bool = false;
var change_count: u64 = 0;

// ------------------------------------------------------------------ handles

fn makeHandle(index: usize, generation: u16) u32 {
    return (@as(u32, generation) << 16) | @as(u32, @intCast(index));
}

fn handleIndex(handle: u32) usize {
    return handle & index_mask;
}

fn handleGeneration(handle: u32) u16 {
    return @truncate(handle >> 16);
}

fn bumpGeneration(generation: u16) u16 {
    const next = generation +% 1;
    // Generation 0 is reserved for "invalid handle".
    return if (next == 0) 1 else next;
}

fn getScene(handle: u32) ?*SceneSlot {
    if (handle == 0) return null;
    const index = handleIndex(handle);
    if (index >= slots.len) return null;
    const slot = &slots[index];
    if (!slot.used or slot.generation != handleGeneration(handle)) return null;
    return slot;
}

fn allocSlot() ?usize {
    // Always start at 0 so a freed slot is reused immediately: the generation
    // then rejects the previous handle of that slot.
    for (0..slots.len) |index| {
        const slot = &slots[index];
        if (slot.used) continue;
        const generation = slot.generation;
        slot.* = .{ .used = true, .generation = generation };
        return index;
    }
    return null;
}

// ---------------------------------------------------------------- registry

pub export fn bz_scene_register(id: u64, name: [*]const u8, name_len: usize) u32 {
    const index = allocSlot() orelse return 0;
    const slot = &slots[index];
    slot.id = id;
    const count = @min(name_len, max_name_len);
    if (count > 0) @memcpy(slot.name[0..count], name[0..count]);
    slot.name_len = @intCast(count);

    const handle = makeHandle(index, slot.generation);
    order[order_count] = handle;
    order_count += 1;
    return handle;
}

pub export fn bz_scene_unregister(handle: u32) void {
    _ = getScene(handle) orelse return;

    var position: usize = 0;
    while (position < order_count) : (position += 1) {
        if (order[position] != handle) continue;
        var next = position;
        while (next + 1 < order_count) : (next += 1) {
            order[next] = order[next + 1];
        }
        order_count -= 1;
        order[order_count] = 0;
        break;
    }

    if (current == handle) current = 0;
    if (start == handle) start = 0;

    const slot = getScene(handle).?;
    slot.used = false;
    slot.generation = bumpGeneration(slot.generation);
    slot.id = 0;
    slot.name_len = 0;
}

pub export fn bz_scene_is_valid(handle: u32) bool {
    return getScene(handle) != null;
}

pub export fn bz_scene_get_id(handle: u32) u64 {
    const slot = getScene(handle) orelse return 0;
    return slot.id;
}

pub export fn bz_scene_set_id(handle: u32, id: u64) bool {
    const slot = getScene(handle) orelse return false;
    slot.id = id;
    return true;
}

/// Copy the name into out (truncated to out_len) and return the full stored
/// length, so the caller can detect truncation.
pub export fn bz_scene_get_name(handle: u32, out: [*]u8, out_len: usize) usize {
    const slot = getScene(handle) orelse return 0;
    const length: usize = slot.name_len;
    const count = @min(length, out_len);
    if (count > 0) @memcpy(out[0..count], slot.name[0..count]);
    return length;
}

pub export fn bz_scene_set_name(handle: u32, name: [*]const u8, name_len: usize) bool {
    const slot = getScene(handle) orelse return false;
    const count = @min(name_len, max_name_len);
    if (count > 0) @memcpy(slot.name[0..count], name[0..count]);
    slot.name_len = @intCast(count);
    return true;
}

pub export fn bz_scene_count() u32 {
    return @intCast(order_count);
}

/// Handle at a position of the registration order, or 0 when out of range.
pub export fn bz_scene_get_at(index: u32) u32 {
    if (index >= order_count) return 0;
    return order[index];
}

pub export fn bz_scene_find_by_id(id: u64) u32 {
    for (order[0..order_count]) |handle| {
        const slot = getScene(handle) orelse continue;
        if (slot.id == id) return handle;
    }
    return 0;
}

pub export fn bz_scene_find_by_name(name: [*]const u8, name_len: usize) u32 {
    const count = @min(name_len, max_name_len);
    for (order[0..order_count]) |handle| {
        const slot = getScene(handle) orelse continue;
        if (slot.name_len != count) continue;
        if (std.mem.eql(u8, slot.name[0..count], name[0..count])) return handle;
    }
    return 0;
}

// --------------------------------------------------------- current / start

pub export fn bz_scene_get_current() u32 {
    return current;
}

pub export fn bz_scene_set_current(handle: u32) bool {
    if (handle == 0) {
        current = 0;
        return true;
    }
    if (getScene(handle) == null) return false;
    current = handle;
    return true;
}

pub export fn bz_scene_is_current(handle: u32) bool {
    return handle != 0 and current == handle and getScene(handle) != null;
}

pub export fn bz_scene_get_start() u32 {
    return start;
}

pub export fn bz_scene_set_start(handle: u32) bool {
    if (handle == 0) {
        start = 0;
        return true;
    }
    if (getScene(handle) == null) return false;
    start = handle;
    return true;
}

pub export fn bz_scene_is_start(handle: u32) bool {
    return handle != 0 and start == handle and getScene(handle) != null;
}

// ---------------------------------------------------------- events/flags

pub export fn bz_scene_is_dirty() bool {
    return dirty;
}

pub export fn bz_scene_set_dirty(value: bool) void {
    dirty = value;
}

/// Number of scene change notifications (cleared or loaded) since the reset.
pub export fn bz_scene_change_count() u64 {
    return change_count;
}

/// Record a scene change. The C++ shell calls this right before triggering its
/// Event<> so the counter stays in sync with the event.
pub export fn bz_scene_notify_changed() void {
    change_count +%= 1;
}

/// Reset the process-wide state (engine startup and unit tests).
pub export fn bz_scene_reset() void {
    for (&slots) |*slot| slot.* = .{};
    for (&order) |*entry| entry.* = 0;
    order_count = 0;
    current = 0;
    start = 0;
    dirty = false;
    change_count = 0;
}

// ------------------------------------------------------------------ tests

const testing = std.testing;

fn resetAll() void {
    bz_scene_reset();
}

fn registerName(id: u64, name: []const u8) u32 {
    return bz_scene_register(id, name.ptr, name.len);
}

fn readName(handle: u32, buffer: []u8) []const u8 {
    const length = bz_scene_get_name(handle, buffer.ptr, buffer.len);
    return buffer[0..@min(length, buffer.len)];
}

test "register and unregister" {
    resetAll();
    const handle = registerName(10, "Main");
    try testing.expect(handle != 0);
    try testing.expect(bz_scene_is_valid(handle));
    try testing.expectEqual(@as(u32, 1), bz_scene_count());
    try testing.expectEqual(@as(u64, 10), bz_scene_get_id(handle));

    bz_scene_unregister(handle);
    try testing.expect(!bz_scene_is_valid(handle));
    try testing.expectEqual(@as(u32, 0), bz_scene_count());
}

test "registration order is kept" {
    resetAll();
    const first = registerName(1, "First");
    const second = registerName(2, "Second");
    const third = registerName(3, "Third");

    try testing.expectEqual(first, bz_scene_get_at(0));
    try testing.expectEqual(second, bz_scene_get_at(1));
    try testing.expectEqual(third, bz_scene_get_at(2));
    try testing.expectEqual(@as(u32, 0), bz_scene_get_at(3));

    bz_scene_unregister(second);
    try testing.expectEqual(@as(u32, 2), bz_scene_count());
    try testing.expectEqual(first, bz_scene_get_at(0));
    try testing.expectEqual(third, bz_scene_get_at(1));
}

test "current scene" {
    resetAll();
    const first = registerName(1, "First");
    const second = registerName(2, "Second");

    try testing.expectEqual(@as(u32, 0), bz_scene_get_current());
    try testing.expect(bz_scene_set_current(first));
    try testing.expectEqual(first, bz_scene_get_current());
    try testing.expect(bz_scene_is_current(first));
    try testing.expect(!bz_scene_is_current(second));

    try testing.expect(bz_scene_set_current(second));
    try testing.expectEqual(second, bz_scene_get_current());
    try testing.expect(!bz_scene_is_current(first));

    // 0 clears the current scene; unknown handles are rejected.
    try testing.expect(bz_scene_set_current(0));
    try testing.expectEqual(@as(u32, 0), bz_scene_get_current());
    try testing.expect(!bz_scene_set_current(0xFFFF_FFFF));
}

test "start scene" {
    resetAll();
    const handle = registerName(5, "Startup");
    try testing.expect(bz_scene_set_start(handle));
    try testing.expectEqual(handle, bz_scene_get_start());
    try testing.expect(bz_scene_is_start(handle));
    try testing.expect(bz_scene_set_start(0));
    try testing.expectEqual(@as(u32, 0), bz_scene_get_start());
}

test "lookup by id and name" {
    resetAll();
    const alpha = registerName(7, "Alpha");
    const beta = registerName(9, "Beta");
    _ = alpha;

    try testing.expectEqual(beta, bz_scene_find_by_id(9));
    try testing.expectEqual(@as(u32, 0), bz_scene_find_by_id(8));
    try testing.expectEqual(beta, bz_scene_find_by_name("Beta".ptr, 4));
    try testing.expectEqual(@as(u32, 0), bz_scene_find_by_name("Nope".ptr, 4));

    var buffer: [16]u8 = undefined;
    try testing.expectEqualStrings("Beta", readName(beta, &buffer));
}

test "generation rejects recycled handles" {
    resetAll();
    const first = registerName(1, "First");
    const first_index = handleIndex(first);
    bz_scene_unregister(first);
    try testing.expect(!bz_scene_is_valid(first));

    // The allocator always reuses the lowest free slot.
    const second = registerName(2, "Second");
    try testing.expectEqual(first_index, handleIndex(second));
    try testing.expect(first != second);
    try testing.expect(!bz_scene_is_valid(first));
    try testing.expect(bz_scene_is_valid(second));
    try testing.expect(handleGeneration(first) != handleGeneration(second));

    // Operations on the stale handle are no-ops.
    var buffer: [16]u8 = undefined;
    try testing.expectEqual(@as(usize, 0), bz_scene_get_name(first, &buffer, buffer.len));
    try testing.expect(!bz_scene_set_id(first, 3));
    try testing.expect(!bz_scene_set_current(first));
}

test "unregister clears current and start" {
    resetAll();
    const handle = registerName(1, "Scene");
    try testing.expect(bz_scene_set_current(handle));
    try testing.expect(bz_scene_set_start(handle));

    bz_scene_unregister(handle);
    try testing.expectEqual(@as(u32, 0), bz_scene_get_current());
    try testing.expectEqual(@as(u32, 0), bz_scene_get_start());
}

test "dirty flag and change counter" {
    resetAll();
    try testing.expect(!bz_scene_is_dirty());
    bz_scene_set_dirty(true);
    try testing.expect(bz_scene_is_dirty());
    bz_scene_set_dirty(false);
    try testing.expect(!bz_scene_is_dirty());

    try testing.expectEqual(@as(u64, 0), bz_scene_change_count());
    bz_scene_notify_changed();
    bz_scene_notify_changed();
    try testing.expectEqual(@as(u64, 2), bz_scene_change_count());
}

test "invalid handles are rejected" {
    resetAll();
    try testing.expect(!bz_scene_is_valid(0));
    try testing.expectEqual(@as(u64, 0), bz_scene_get_id(0));
    try testing.expectEqual(@as(u32, 0), bz_scene_get_current());
    try testing.expect(!bz_scene_set_current(0xFFFF_FFFF));
    try testing.expect(!bz_scene_set_start(0xFFFF_FFFF));
    try testing.expectEqual(@as(u32, 0), bz_scene_find_by_id(0));
}
