// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig hierarchy core for GameObject, with the flat C ABI declared in
//! game_object.h.
//!
//! The C++ GameObject keeps owning the std::shared_ptr / std::weak_ptr
//! lifetime, while this table is the source of truth for the hierarchy
//! bookkeeping: name, parent, ordered children and the active flag.
//!
//! Handles are opaque u32 values: the low 16 bits are a slot index and the
//! high 16 bits a generation. Destroying an object bumps the generation, so an
//! old handle is rejected instead of resolving to the recycled slot.
//!
//! The table is fixed-size and allocation free (no allocator crosses the C
//! ABI). Like the C++ original it is not thread safe.

const std = @import("std");

const slot_count = 1 << 16;
const child_entry_count = 1 << 18;
const max_name_len = 127;

const index_mask: u32 = 0xFFFF;
const invalid_entry: u32 = 0xFFFF_FFFF;

const ObjectSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    name_len: u8 = 0,
    name: [max_name_len]u8 = undefined,
    parent: u32 = 0,
    first_child: u32 = invalid_entry,
    last_child: u32 = invalid_entry,
    child_count: u32 = 0,
    active: bool = true,
};

const ChildEntry = struct {
    child: u32 = 0,
    next: u32 = invalid_entry,
};

var objects: [slot_count]ObjectSlot = @splat(.{});
var object_next: usize = 0;

var child_entries: [child_entry_count]ChildEntry = @splat(.{});
var child_free_head: u32 = 0;
var child_pool_ready: bool = false;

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

fn getObject(handle: u32) ?*ObjectSlot {
    if (handle == 0) return null;
    const index = handleIndex(handle);
    if (index >= objects.len) return null;
    const slot = &objects[index];
    if (!slot.used or slot.generation != handleGeneration(handle)) return null;
    return slot;
}

fn allocObject() ?u32 {
    var offset: usize = 0;
    while (offset < objects.len) : (offset += 1) {
        const index = (object_next + offset) % objects.len;
        const slot = &objects[index];
        if (slot.used) continue;
        object_next = (index + 1) % objects.len;
        const generation = slot.generation;
        slot.* = .{ .used = true, .generation = generation };
        return makeHandle(index, generation);
    }
    return null;
}

// ------------------------------------------------------------ child entries

fn initChildPool() void {
    if (child_pool_ready) return;
    for (0..child_entries.len) |i| {
        child_entries[i] = .{
            .child = 0,
            .next = if (i + 1 < child_entries.len) @intCast(i + 1) else invalid_entry,
        };
    }
    child_free_head = 0;
    child_pool_ready = true;
}

fn allocChildEntry() ?u32 {
    initChildPool();
    if (child_free_head == invalid_entry) return null;
    const index = child_free_head;
    child_free_head = child_entries[index].next;
    child_entries[index] = .{};
    return index;
}

fn freeChildEntry(index: u32) void {
    child_entries[index] = .{ .next = child_free_head };
    child_free_head = index;
}

// ---------------------------------------------------------------- hierarchy

fn isAncestor(ancestor: u32, node: u32) bool {
    var current = getObject(node) orelse return false;
    var parent = current.parent;
    while (parent != 0) {
        if (parent == ancestor) return true;
        current = getObject(parent) orelse return false;
        parent = current.parent;
    }
    return false;
}

/// Remove a child from a parent's ordered list. Clears the child's parent when
/// it still points at this parent.
fn unlinkChild(parent_handle: u32, parent: *ObjectSlot, child_handle: u32) bool {
    var previous: u32 = invalid_entry;
    var current = parent.first_child;
    while (current != invalid_entry) {
        const next = child_entries[current].next;
        if (child_entries[current].child == child_handle) {
            if (previous == invalid_entry) {
                parent.first_child = next;
            } else {
                child_entries[previous].next = next;
            }
            if (parent.last_child == current) parent.last_child = previous;
            if (parent.child_count > 0) parent.child_count -= 1;
            freeChildEntry(current);
            if (getObject(child_handle)) |child| {
                if (child.parent == parent_handle) child.parent = 0;
            }
            return true;
        }
        previous = current;
        current = next;
    }
    return false;
}

fn destroyChildren(slot: *ObjectSlot, handle: u32) void {
    var current = slot.first_child;
    while (current != invalid_entry) {
        const next = child_entries[current].next;
        const child_handle = child_entries[current].child;
        if (getObject(child_handle)) |child| {
            if (child.parent == handle) child.parent = 0;
        }
        freeChildEntry(current);
        current = next;
    }
    slot.first_child = invalid_entry;
    slot.last_child = invalid_entry;
    slot.child_count = 0;
}

pub export fn bz_go_create(name: [*]const u8, name_len: usize) u32 {
    const handle = allocObject() orelse return 0;
    const slot = getObject(handle).?;
    slot.name_len = 0;
    slot.parent = 0;
    slot.first_child = invalid_entry;
    slot.last_child = invalid_entry;
    slot.child_count = 0;
    slot.active = true;
    _ = bz_go_set_name(handle, name, name_len);
    return handle;
}

pub export fn bz_go_destroy(handle: u32) void {
    const slot = getObject(handle) orelse return;

    if (slot.parent != 0) {
        if (getObject(slot.parent)) |parent| {
            _ = unlinkChild(slot.parent, parent, handle);
        }
        slot.parent = 0;
    }

    destroyChildren(slot, handle);

    slot.used = false;
    slot.generation = bumpGeneration(slot.generation);
}

pub export fn bz_go_is_valid(handle: u32) bool {
    return getObject(handle) != null;
}

pub export fn bz_go_set_name(handle: u32, name: [*]const u8, name_len: usize) bool {
    const slot = getObject(handle) orelse return false;
    const count = @min(name_len, max_name_len);
    if (count > 0) {
        @memcpy(slot.name[0..count], name[0..count]);
    }
    slot.name_len = @intCast(count);
    return true;
}

/// Copy the name into out (truncated to out_len) and return the full stored
/// length, so the caller can detect truncation.
pub export fn bz_go_get_name(handle: u32, out: [*]u8, out_len: usize) usize {
    const slot = getObject(handle) orelse return 0;
    const length: usize = slot.name_len;
    const count = @min(length, out_len);
    if (count > 0) {
        @memcpy(out[0..count], slot.name[0..count]);
    }
    return length;
}

pub export fn bz_go_get_parent(handle: u32) u32 {
    const slot = getObject(handle) orelse return 0;
    return slot.parent;
}

/// Append child to parent (or move it to the end when it already is a child).
/// Returns false for invalid handles, self-parenting and cycles.
pub export fn bz_go_add_child(parent_handle: u32, child_handle: u32) bool {
    const parent = getObject(parent_handle) orelse return false;
    const child = getObject(child_handle) orelse return false;
    if (parent_handle == child_handle) return false;
    // The child would become an ancestor of (or equal to) its own parent.
    if (isAncestor(child_handle, parent_handle)) return false;

    // Reserve before detaching so a full pool never loses the old parent link.
    const entry = allocChildEntry() orelse return false;

    if (child.parent != 0) {
        if (getObject(child.parent)) |old_parent| {
            _ = unlinkChild(child.parent, old_parent, child_handle);
        }
        child.parent = 0;
    }

    child_entries[entry] = .{ .child = child_handle, .next = invalid_entry };
    if (parent.last_child == invalid_entry) {
        parent.first_child = entry;
    } else {
        child_entries[parent.last_child].next = entry;
    }
    parent.last_child = entry;
    parent.child_count += 1;
    child.parent = parent_handle;
    return true;
}

pub export fn bz_go_remove_child(parent_handle: u32, child_handle: u32) bool {
    const parent = getObject(parent_handle) orelse return false;
    return unlinkChild(parent_handle, parent, child_handle);
}

/// Remove an object from its parent, keeping the object alive.
pub export fn bz_go_detach(handle: u32) bool {
    const child = getObject(handle) orelse return false;
    const parent_handle = child.parent;
    if (parent_handle == 0) return false;
    if (getObject(parent_handle)) |parent| {
        return unlinkChild(parent_handle, parent, handle);
    }
    child.parent = 0;
    return false;
}

pub export fn bz_go_get_child_count(handle: u32) u32 {
    const slot = getObject(handle) orelse return 0;
    return slot.child_count;
}

pub export fn bz_go_get_child(handle: u32, index: u32) u32 {
    const slot = getObject(handle) orelse return 0;
    if (index >= slot.child_count) return 0;
    var current = slot.first_child;
    var remaining = index;
    while (remaining > 0 and current != invalid_entry) : (remaining -= 1) {
        current = child_entries[current].next;
    }
    if (current == invalid_entry) return 0;
    return child_entries[current].child;
}

pub export fn bz_go_is_parent_of(ancestor: u32, descendant: u32) bool {
    if (getObject(ancestor) == null or getObject(descendant) == null) return false;
    return isAncestor(ancestor, descendant);
}

pub export fn bz_go_set_active(handle: u32, active: bool) bool {
    const slot = getObject(handle) orelse return false;
    slot.active = active;
    return true;
}

pub export fn bz_go_get_active(handle: u32) bool {
    const slot = getObject(handle) orelse return false;
    return slot.active;
}

// ------------------------------------------------------------------ tests

const testing = std.testing;

fn resetAll() void {
    for (&objects) |*slot| slot.* = .{};
    object_next = 0;
    for (&child_entries) |*entry| entry.* = .{};
    child_free_head = 0;
    child_pool_ready = false;
    initChildPool();
}

fn createName(name: []const u8) u32 {
    return bz_go_create(name.ptr, name.len);
}

fn readName(handle: u32, buffer: []u8) []const u8 {
    const length = bz_go_get_name(handle, buffer.ptr, buffer.len);
    return buffer[0..@min(length, buffer.len)];
}

test "create and rename" {
    resetAll();
    const go = createName("Player");
    try testing.expect(go != 0);
    try testing.expect(bz_go_is_valid(go));

    var buffer: [64]u8 = undefined;
    try testing.expectEqualStrings("Player", readName(go, &buffer));

    try testing.expect(bz_go_set_name(go, "Enemy".ptr, "Enemy".len));
    try testing.expectEqualStrings("Enemy", readName(go, &buffer));
}

test "name getter reports the full length and truncates" {
    resetAll();
    const go = createName("LongName");
    var small: [3]u8 = undefined;
    try testing.expectEqual(@as(usize, 8), bz_go_get_name(go, &small, small.len));
    try testing.expectEqualStrings("Lon", small[0..]);
}

test "parent, detach and defaults" {
    resetAll();
    const parent = createName("Parent");
    const child = createName("Child");

    try testing.expectEqual(@as(u32, 0), bz_go_get_parent(child));
    try testing.expect(bz_go_add_child(parent, child));
    try testing.expectEqual(parent, bz_go_get_parent(child));
    try testing.expectEqual(@as(u32, 1), bz_go_get_child_count(parent));

    try testing.expect(bz_go_detach(child));
    try testing.expectEqual(@as(u32, 0), bz_go_get_parent(child));
    try testing.expectEqual(@as(u32, 0), bz_go_get_child_count(parent));
}

test "reparent moves between parents" {
    resetAll();
    const first = createName("First");
    const second = createName("Second");
    const child = createName("Child");

    try testing.expect(bz_go_add_child(first, child));
    try testing.expect(bz_go_add_child(second, child));
    try testing.expectEqual(@as(u32, 0), bz_go_get_child_count(first));
    try testing.expectEqual(@as(u32, 1), bz_go_get_child_count(second));
    try testing.expectEqual(second, bz_go_get_parent(child));
    try testing.expectEqual(child, bz_go_get_child(second, 0));
}

test "children keep insertion order and re-adding moves to the end" {
    resetAll();
    const parent = createName("Parent");
    const a = createName("A");
    const b = createName("B");
    const c = createName("C");

    try testing.expect(bz_go_add_child(parent, a));
    try testing.expect(bz_go_add_child(parent, b));
    try testing.expect(bz_go_add_child(parent, c));
    try testing.expectEqual(@as(u32, 3), bz_go_get_child_count(parent));
    try testing.expectEqual(a, bz_go_get_child(parent, 0));
    try testing.expectEqual(b, bz_go_get_child(parent, 1));
    try testing.expectEqual(c, bz_go_get_child(parent, 2));

    // The C++ AddChild removes then appends, so an existing child moves last.
    try testing.expect(bz_go_add_child(parent, a));
    try testing.expectEqual(@as(u32, 3), bz_go_get_child_count(parent));
    try testing.expectEqual(b, bz_go_get_child(parent, 0));
    try testing.expectEqual(c, bz_go_get_child(parent, 1));
    try testing.expectEqual(a, bz_go_get_child(parent, 2));
}

test "self parenting and cycles are rejected" {
    resetAll();
    const root = createName("Root");
    const child = createName("Child");
    const grandchild = createName("Grandchild");

    try testing.expect(!bz_go_add_child(root, root));
    try testing.expect(bz_go_add_child(root, child));
    try testing.expect(bz_go_add_child(child, grandchild));

    // root is an ancestor of grandchild, so grandchild can't become root's parent.
    try testing.expect(!bz_go_add_child(grandchild, root));
    try testing.expectEqual(@as(u32, 0), bz_go_get_parent(root));
    try testing.expectEqual(child, bz_go_get_parent(grandchild));

    try testing.expect(bz_go_is_parent_of(root, grandchild));
    try testing.expect(!bz_go_is_parent_of(grandchild, root));
    try testing.expect(!bz_go_is_parent_of(root, root));
}

test "active flag" {
    resetAll();
    const go = createName("Go");
    try testing.expect(bz_go_get_active(go));
    try testing.expect(bz_go_set_active(go, false));
    try testing.expect(!bz_go_get_active(go));
    try testing.expect(bz_go_set_active(go, true));
    try testing.expect(bz_go_get_active(go));
}

test "generation rejects recycled handles" {
    resetAll();
    const first = createName("First");
    const firstIndex = handleIndex(first);
    bz_go_destroy(first);
    try testing.expect(!bz_go_is_valid(first));

    // Force the allocator back to the freed slot so the index is reused.
    object_next = firstIndex;
    const second = createName("Second");
    try testing.expectEqual(firstIndex, handleIndex(second));
    try testing.expect(first != second);
    try testing.expect(!bz_go_is_valid(first));
    try testing.expect(bz_go_is_valid(second));

    // Operations on the stale handle are no-ops.
    var buffer: [16]u8 = undefined;
    try testing.expectEqual(@as(usize, 0), bz_go_get_name(first, &buffer, buffer.len));
    try testing.expect(!bz_go_set_active(first, false));
}

test "destroy detaches from the parent and orphans children" {
    resetAll();
    const parent = createName("Parent");
    const middle = createName("Middle");
    const leaf = createName("Leaf");

    try testing.expect(bz_go_add_child(parent, middle));
    try testing.expect(bz_go_add_child(middle, leaf));

    bz_go_destroy(middle);
    try testing.expectEqual(@as(u32, 0), bz_go_get_child_count(parent));
    try testing.expectEqual(@as(u32, 0), bz_go_get_parent(leaf));
    try testing.expect(!bz_go_is_valid(middle));
}

test "invalid handles are rejected" {
    resetAll();
    try testing.expect(!bz_go_is_valid(0));
    try testing.expectEqual(@as(u32, 0), bz_go_get_parent(0));
    try testing.expectEqual(@as(u32, 0), bz_go_get_child_count(0));
    try testing.expectEqual(@as(u32, 0), bz_go_get_child(0, 0));
    try testing.expect(!bz_go_add_child(0, 0));
    try testing.expect(!bz_go_remove_child(0, 0));
    try testing.expect(!bz_go_detach(0));
    try testing.expect(!bz_go_get_active(0));
}
