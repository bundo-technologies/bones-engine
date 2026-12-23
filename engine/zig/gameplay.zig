// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig gameplay bookkeeping core, with the flat C ABI declared in gameplay.h.
//!
//! This module owns the pure bookkeeping that used to live in the C++ gameplay
//! classes: the ordered component lists (per GameObject and per component
//! type), the enabled/awake/started flags, the FIFO destruction queues, the
//! game state and the live counters. The C++ side keeps owning the
//! std::shared_ptr lifetime and still calls Awake/Start/Update itself.
//!
//! Handles are opaque u32 values: the low 16 bits are a slot index and the high
//! 16 bits a generation. Destroying a slot bumps the generation, so an old
//! handle is rejected instead of resolving to the recycled slot. Handle 0 is
//! always invalid.
//!
//! The tables are fixed-size and allocation free (no allocator crosses the C
//! ABI). Like the C++ original this is not thread safe.

const std = @import("std");

const slot_count: usize = 1 << 16;
const entry_count: usize = 1 << 18;
const type_count: usize = 1024;
const queue_capacity: usize = 1 << 16;

const index_mask: u32 = 0xFFFF;
const invalid_entry: u32 = 0xFFFF_FFFF;

// ---------------------------------------------------------------- types

/// Mirrors the C++ GameState enum (Stopped, Paused, Starting, Playing).
pub const BzGameState = enum(c_int) {
    stopped = 0,
    paused = 1,
    starting = 2,
    playing = 3,
};

const ObjectSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    first_entry: u32 = invalid_entry,
    last_entry: u32 = invalid_entry,
    component_count: u32 = 0,
};

const ComponentEntry = struct {
    component: u32 = 0,
    prev: u32 = invalid_entry,
    next: u32 = invalid_entry,
};

const ComponentSlot = struct {
    used: bool = false,
    generation: u16 = 1,
    object: u32 = 0,
    type_id: u64 = 0,
    enabled: bool = true,
    awake: bool = false,
    started: bool = false,
    object_entry: u32 = invalid_entry,
    type_prev: u32 = invalid_entry,
    type_next: u32 = invalid_entry,
};

const TypeSlot = struct {
    used: bool = false,
    type_id: u64 = 0,
    first: u32 = invalid_entry,
    last: u32 = invalid_entry,
    count: u32 = 0,
};

const HandleQueue = struct {
    items: [queue_capacity]u32 = @splat(0),
    head: u32 = 0,
    len: u32 = 0,

    fn push(self: *HandleQueue, handle: u32) bool {
        const capacity: u32 = @intCast(queue_capacity);
        if (handle == 0 or self.len >= capacity) return false;
        const index = (self.head + self.len) % capacity;
        self.items[index] = handle;
        self.len += 1;
        return true;
    }

    fn pop(self: *HandleQueue) u32 {
        const capacity: u32 = @intCast(queue_capacity);
        if (self.len == 0) return 0;
        const handle = self.items[self.head];
        self.head = (self.head + 1) % capacity;
        self.len -= 1;
        return handle;
    }

    fn clear(self: *HandleQueue) void {
        self.head = 0;
        self.len = 0;
    }
};

// --------------------------------------------------------------- storage

var objects: [slot_count]ObjectSlot = @splat(.{});
var object_next: usize = 0;
var object_used: u32 = 0;

var components: [slot_count]ComponentSlot = @splat(.{});
var component_next: usize = 0;
var component_used: u32 = 0;

var entries: [entry_count]ComponentEntry = @splat(.{});
var entry_free_head: u32 = 0;
var entry_pool_ready: bool = false;

var types: [type_count]TypeSlot = @splat(.{});

var game_state: BzGameState = .stopped;
var object_destroy_queue: HandleQueue = .{};
var component_destroy_queue: HandleQueue = .{};

// --------------------------------------------------------------- handles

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

fn getComponent(handle: u32) ?*ComponentSlot {
    if (handle == 0) return null;
    const index = handleIndex(handle);
    if (index >= components.len) return null;
    const slot = &components[index];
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

fn allocComponent() ?u32 {
    var offset: usize = 0;
    while (offset < components.len) : (offset += 1) {
        const index = (component_next + offset) % components.len;
        const slot = &components[index];
        if (slot.used) continue;
        component_next = (index + 1) % components.len;
        const generation = slot.generation;
        slot.* = .{ .used = true, .generation = generation };
        return makeHandle(index, generation);
    }
    return null;
}

// ---------------------------------------------------------- entry pool

fn initEntryPool() void {
    if (entry_pool_ready) return;
    for (0..entries.len) |i| {
        entries[i] = .{
            .next = if (i + 1 < entries.len) @intCast(i + 1) else invalid_entry,
        };
    }
    entry_free_head = 0;
    entry_pool_ready = true;
}

fn allocEntry() ?u32 {
    initEntryPool();
    if (entry_free_head == invalid_entry) return null;
    const index = entry_free_head;
    entry_free_head = entries[index].next;
    entries[index] = .{};
    return index;
}

fn freeEntry(index: u32) void {
    entries[index] = .{ .next = entry_free_head };
    entry_free_head = index;
}

// ---------------------------------------------------------- type lists

fn findType(type_id: u64) ?*TypeSlot {
    for (&types) |*slot| {
        if (slot.used and slot.type_id == type_id) return slot;
    }
    return null;
}

fn getOrCreateType(type_id: u64) ?*TypeSlot {
    if (findType(type_id)) |slot| return slot;
    for (&types) |*slot| {
        if (slot.used) continue;
        slot.* = .{ .used = true, .type_id = type_id };
        return slot;
    }
    return null;
}

fn linkType(handle: u32, component: *ComponentSlot, type_slot: *TypeSlot) void {
    component.type_prev = type_slot.last;
    component.type_next = invalid_entry;
    if (type_slot.last == invalid_entry) {
        type_slot.first = handle;
    } else if (getComponent(type_slot.last)) |last| {
        last.type_next = handle;
    }
    type_slot.last = handle;
    type_slot.count += 1;
}

fn unlinkType(component: *ComponentSlot) void {
    if (component.type_id == 0) return;
    const type_slot = findType(component.type_id) orelse return;
    const prev = component.type_prev;
    const next = component.type_next;
    if (prev == invalid_entry) {
        type_slot.first = next;
    } else if (getComponent(prev)) |previous| {
        previous.type_next = next;
    }
    if (next == invalid_entry) {
        type_slot.last = prev;
    } else if (getComponent(next)) |following| {
        following.type_prev = prev;
    }
    if (type_slot.count > 0) type_slot.count -= 1;
    component.type_prev = invalid_entry;
    component.type_next = invalid_entry;
}

// -------------------------------------------------------- object lists

fn linkObject(object_handle: u32, object: *ObjectSlot, component_handle: u32, component: *ComponentSlot, entry_index: u32) void {
    entries[entry_index] = .{
        .component = component_handle,
        .prev = object.last_entry,
        .next = invalid_entry,
    };
    if (object.last_entry == invalid_entry) {
        object.first_entry = entry_index;
    } else {
        entries[object.last_entry].next = entry_index;
    }
    object.last_entry = entry_index;
    object.component_count += 1;
    component.object = object_handle;
    component.object_entry = entry_index;
}

fn unlinkObject(component: *ComponentSlot) void {
    if (component.object == 0 or component.object_entry == invalid_entry) return;
    const object = getObject(component.object) orelse {
        component.object = 0;
        component.object_entry = invalid_entry;
        return;
    };
    const entry_index = component.object_entry;
    const prev = entries[entry_index].prev;
    const next = entries[entry_index].next;
    if (prev == invalid_entry) {
        object.first_entry = next;
    } else {
        entries[prev].next = next;
    }
    if (next == invalid_entry) {
        object.last_entry = prev;
    } else {
        entries[next].prev = prev;
    }
    if (object.component_count > 0) object.component_count -= 1;
    freeEntry(entry_index);
    component.object = 0;
    component.object_entry = invalid_entry;
}

// ------------------------------------------------------------- game state

pub export fn bz_gp_set_game_state(state: BzGameState) void {
    game_state = state;
}

pub export fn bz_gp_get_game_state() BzGameState {
    return game_state;
}

// --------------------------------------------------------------- objects

pub export fn bz_gp_object_create() u32 {
    const handle = allocObject() orelse return 0;
    object_used += 1;
    return handle;
}

pub export fn bz_gp_object_destroy(handle: u32) void {
    const object = getObject(handle) orelse return;

    // Detach the components but keep them alive: the C++ side owns their
    // lifetime through shared_ptr and may still hold them in a destroy queue.
    var entry = object.first_entry;
    while (entry != invalid_entry) {
        const next = entries[entry].next;
        const component_handle = entries[entry].component;
        if (getComponent(component_handle)) |component| {
            component.object = 0;
            component.object_entry = invalid_entry;
        }
        freeEntry(entry);
        entry = next;
    }
    object.first_entry = invalid_entry;
    object.last_entry = invalid_entry;
    object.component_count = 0;
    object.used = false;
    object.generation = bumpGeneration(object.generation);
    if (object_used > 0) object_used -= 1;
}

pub export fn bz_gp_object_is_valid(handle: u32) bool {
    return getObject(handle) != null;
}

pub export fn bz_gp_object_count() u32 {
    return object_used;
}

pub export fn bz_gp_object_component_count(handle: u32) u32 {
    const object = getObject(handle) orelse return 0;
    return object.component_count;
}

pub export fn bz_gp_object_component_at(handle: u32, index: u32) u32 {
    const object = getObject(handle) orelse return 0;
    if (index >= object.component_count) return 0;
    var entry = object.first_entry;
    var remaining = index;
    while (remaining > 0 and entry != invalid_entry) : (remaining -= 1) {
        entry = entries[entry].next;
    }
    if (entry == invalid_entry) return 0;
    return entries[entry].component;
}

pub export fn bz_gp_object_add_component(object_handle: u32, component_handle: u32) bool {
    const object = getObject(object_handle) orelse return false;
    const component = getComponent(component_handle) orelse return false;

    // Reserve first so a full entry pool never loses the old object link.
    const entry_index = allocEntry() orelse return false;
    unlinkObject(component);
    linkObject(object_handle, object, component_handle, component, entry_index);
    return true;
}

pub export fn bz_gp_object_remove_component(object_handle: u32, component_handle: u32) bool {
    if (getObject(object_handle) == null) return false;
    const component = getComponent(component_handle) orelse return false;
    if (component.object != object_handle) return false;
    unlinkObject(component);
    return true;
}

// ------------------------------------------------------------ components

pub export fn bz_gp_component_create(object_handle: u32, type_id: u64) u32 {
    var object_slot: ?*ObjectSlot = null;
    if (object_handle != 0) {
        object_slot = getObject(object_handle) orelse return 0;
    }

    var type_slot: ?*TypeSlot = null;
    if (type_id != 0) {
        type_slot = getOrCreateType(type_id) orelse return 0;
    }

    var entry_index: u32 = invalid_entry;
    if (object_slot != null) {
        entry_index = allocEntry() orelse return 0;
    }

    const handle = allocComponent() orelse {
        if (entry_index != invalid_entry) freeEntry(entry_index);
        return 0;
    };
    const component = getComponent(handle).?;
    component.type_id = type_id;
    if (type_slot) |slot| linkType(handle, component, slot);
    if (object_slot) |slot| linkObject(object_handle, slot, handle, component, entry_index);
    component_used += 1;
    return handle;
}

pub export fn bz_gp_component_destroy(handle: u32) void {
    const component = getComponent(handle) orelse return;
    unlinkObject(component);
    unlinkType(component);
    component.used = false;
    component.generation = bumpGeneration(component.generation);
    if (component_used > 0) component_used -= 1;
}

pub export fn bz_gp_component_is_valid(handle: u32) bool {
    return getComponent(handle) != null;
}

pub export fn bz_gp_component_count() u32 {
    return component_used;
}

pub export fn bz_gp_component_object(handle: u32) u32 {
    const component = getComponent(handle) orelse return 0;
    return component.object;
}

pub export fn bz_gp_component_type(handle: u32) u64 {
    const component = getComponent(handle) orelse return 0;
    return component.type_id;
}

pub export fn bz_gp_component_set_enabled(handle: u32, enabled: bool) bool {
    const component = getComponent(handle) orelse return false;
    component.enabled = enabled;
    return true;
}

pub export fn bz_gp_component_get_enabled(handle: u32) bool {
    const component = getComponent(handle) orelse return false;
    return component.enabled;
}

pub export fn bz_gp_component_set_awake(handle: u32, awake: bool) bool {
    const component = getComponent(handle) orelse return false;
    component.awake = awake;
    return true;
}

pub export fn bz_gp_component_get_awake(handle: u32) bool {
    const component = getComponent(handle) orelse return false;
    return component.awake;
}

pub export fn bz_gp_component_set_started(handle: u32, started: bool) bool {
    const component = getComponent(handle) orelse return false;
    component.started = started;
    return true;
}

pub export fn bz_gp_component_get_started(handle: u32) bool {
    const component = getComponent(handle) orelse return false;
    return component.started;
}

// ------------------------------------------------------------ type lists

pub export fn bz_gp_component_count_for_type(type_id: u64) u32 {
    const type_slot = findType(type_id) orelse return 0;
    return type_slot.count;
}

pub export fn bz_gp_component_at_type(type_id: u64, index: u32) u32 {
    const type_slot = findType(type_id) orelse return 0;
    if (index >= type_slot.count) return 0;
    var handle = type_slot.first;
    var remaining = index;
    while (remaining > 0 and handle != invalid_entry) : (remaining -= 1) {
        const component = getComponent(handle) orelse return 0;
        handle = component.type_next;
    }
    if (handle == invalid_entry) return 0;
    return handle;
}

// ------------------------------------------------------- destroy queues

pub export fn bz_gp_object_destroy_queue_push(handle: u32) bool {
    return object_destroy_queue.push(handle);
}

pub export fn bz_gp_object_destroy_queue_pop() u32 {
    return object_destroy_queue.pop();
}

pub export fn bz_gp_object_destroy_queue_count() u32 {
    return object_destroy_queue.len;
}

pub export fn bz_gp_object_destroy_queue_clear() void {
    object_destroy_queue.clear();
}

pub export fn bz_gp_component_destroy_queue_push(handle: u32) bool {
    return component_destroy_queue.push(handle);
}

pub export fn bz_gp_component_destroy_queue_pop() u32 {
    return component_destroy_queue.pop();
}

pub export fn bz_gp_component_destroy_queue_count() u32 {
    return component_destroy_queue.len;
}

pub export fn bz_gp_component_destroy_queue_clear() void {
    component_destroy_queue.clear();
}

// ---------------------------------------------------------------- reset

pub export fn bz_gp_reset() void {
    for (&objects) |*slot| slot.* = .{};
    object_next = 0;
    object_used = 0;
    for (&components) |*slot| slot.* = .{};
    component_next = 0;
    component_used = 0;
    for (&entries) |*entry| entry.* = .{};
    entry_free_head = 0;
    entry_pool_ready = false;
    for (&types) |*slot| slot.* = .{};
    object_destroy_queue = .{};
    component_destroy_queue = .{};
    game_state = .stopped;
}

// ----------------------------------------------------------------- tests

const testing = std.testing;

test "object component list keeps insertion order" {
    bz_gp_reset();
    const object = bz_gp_object_create();
    try testing.expect(object != 0);
    try testing.expect(bz_gp_object_is_valid(object));

    const a = bz_gp_component_create(object, 0);
    const b = bz_gp_component_create(object, 0);
    const c = bz_gp_component_create(object, 0);
    try testing.expect(a != 0 and b != 0 and c != 0);

    try testing.expectEqual(@as(u32, 3), bz_gp_object_component_count(object));
    try testing.expectEqual(a, bz_gp_object_component_at(object, 0));
    try testing.expectEqual(b, bz_gp_object_component_at(object, 1));
    try testing.expectEqual(c, bz_gp_object_component_at(object, 2));

    try testing.expect(bz_gp_object_remove_component(object, b));
    try testing.expectEqual(@as(u32, 2), bz_gp_object_component_count(object));
    try testing.expectEqual(a, bz_gp_object_component_at(object, 0));
    try testing.expectEqual(c, bz_gp_object_component_at(object, 1));
    // Removing a component from its object keeps the component alive.
    try testing.expect(bz_gp_component_is_valid(b));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_object(b));

    // Re-adding an existing component moves it to the end.
    try testing.expect(bz_gp_object_add_component(object, a));
    try testing.expectEqual(c, bz_gp_object_component_at(object, 0));
    try testing.expectEqual(a, bz_gp_object_component_at(object, 1));
}

test "component flags reject invalid handles" {
    bz_gp_reset();
    const object = bz_gp_object_create();
    const component = bz_gp_component_create(object, 0);

    try testing.expect(bz_gp_component_get_enabled(component));
    try testing.expect(bz_gp_component_set_enabled(component, false));
    try testing.expect(!bz_gp_component_get_enabled(component));

    try testing.expect(!bz_gp_component_get_awake(component));
    try testing.expect(bz_gp_component_set_awake(component, true));
    try testing.expect(bz_gp_component_get_awake(component));

    try testing.expect(!bz_gp_component_get_started(component));
    try testing.expect(bz_gp_component_set_started(component, true));
    try testing.expect(bz_gp_component_get_started(component));

    try testing.expect(!bz_gp_component_set_enabled(0, true));
    try testing.expect(!bz_gp_component_get_enabled(0));
    try testing.expect(!bz_gp_component_set_started(0xFFFF_FFFF, true));
}

test "destroy queues are FIFO" {
    bz_gp_reset();
    const a = bz_gp_object_create();
    const b = bz_gp_object_create();
    const c = bz_gp_object_create();

    try testing.expect(bz_gp_object_destroy_queue_push(a));
    try testing.expect(bz_gp_object_destroy_queue_push(b));
    try testing.expect(bz_gp_object_destroy_queue_push(c));
    try testing.expect(!bz_gp_object_destroy_queue_push(0));
    try testing.expectEqual(@as(u32, 3), bz_gp_object_destroy_queue_count());

    try testing.expectEqual(a, bz_gp_object_destroy_queue_pop());
    try testing.expectEqual(b, bz_gp_object_destroy_queue_pop());
    try testing.expectEqual(c, bz_gp_object_destroy_queue_pop());
    try testing.expectEqual(@as(u32, 0), bz_gp_object_destroy_queue_pop());
    try testing.expectEqual(@as(u32, 0), bz_gp_object_destroy_queue_count());

    const component = bz_gp_component_create(0, 7);
    try testing.expect(bz_gp_component_destroy_queue_push(component));
    try testing.expectEqual(component, bz_gp_component_destroy_queue_pop());
    try testing.expectEqual(@as(u32, 0), bz_gp_component_destroy_queue_pop());

    try testing.expect(bz_gp_object_destroy_queue_push(a));
    bz_gp_object_destroy_queue_clear();
    try testing.expectEqual(@as(u32, 0), bz_gp_object_destroy_queue_count());
}

test "game state mirrors the C++ enum" {
    bz_gp_reset();
    try testing.expectEqual(BzGameState.stopped, bz_gp_get_game_state());

    bz_gp_set_game_state(.playing);
    try testing.expectEqual(BzGameState.playing, bz_gp_get_game_state());
    bz_gp_set_game_state(.paused);
    try testing.expectEqual(BzGameState.paused, bz_gp_get_game_state());
    bz_gp_set_game_state(.starting);
    try testing.expectEqual(BzGameState.starting, bz_gp_get_game_state());

    bz_gp_reset();
    try testing.expectEqual(BzGameState.stopped, bz_gp_get_game_state());
}

test "generation rejects recycled object handles" {
    bz_gp_reset();
    const first = bz_gp_object_create();
    const first_index = handleIndex(first);
    bz_gp_object_destroy(first);
    try testing.expect(!bz_gp_object_is_valid(first));

    // Force the allocator back to the freed slot so the index is reused.
    object_next = first_index;
    const second = bz_gp_object_create();
    try testing.expectEqual(first_index, handleIndex(second));
    try testing.expect(first != second);
    try testing.expect(!bz_gp_object_is_valid(first));
    try testing.expect(bz_gp_object_is_valid(second));
    try testing.expectEqual(@as(u32, 0), bz_gp_object_component_count(first));
}

test "generation rejects recycled component handles" {
    bz_gp_reset();
    const first = bz_gp_component_create(0, 9);
    const first_index = handleIndex(first);
    bz_gp_component_destroy(first);
    try testing.expect(!bz_gp_component_is_valid(first));

    component_next = first_index;
    const second = bz_gp_component_create(0, 9);
    try testing.expectEqual(first_index, handleIndex(second));
    try testing.expect(first != second);
    try testing.expect(!bz_gp_component_is_valid(first));
    try testing.expect(bz_gp_component_is_valid(second));

    // Operations on the stale handle are no-ops.
    try testing.expect(!bz_gp_component_set_enabled(first, false));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_object(first));
}

test "component type lists keep order across removals" {
    bz_gp_reset();
    const a = bz_gp_component_create(0, 42);
    const b = bz_gp_component_create(0, 42);
    const c = bz_gp_component_create(0, 42);
    const other = bz_gp_component_create(0, 7);

    try testing.expectEqual(@as(u32, 3), bz_gp_component_count_for_type(42));
    try testing.expectEqual(a, bz_gp_component_at_type(42, 0));
    try testing.expectEqual(b, bz_gp_component_at_type(42, 1));
    try testing.expectEqual(c, bz_gp_component_at_type(42, 2));
    try testing.expectEqual(@as(u32, 1), bz_gp_component_count_for_type(7));
    try testing.expectEqual(other, bz_gp_component_at_type(7, 0));

    bz_gp_component_destroy(b);
    try testing.expectEqual(@as(u32, 2), bz_gp_component_count_for_type(42));
    try testing.expectEqual(a, bz_gp_component_at_type(42, 0));
    try testing.expectEqual(c, bz_gp_component_at_type(42, 1));
}

test "object destroy detaches its components" {
    bz_gp_reset();
    const object = bz_gp_object_create();
    const a = bz_gp_component_create(object, 3);
    const b = bz_gp_component_create(object, 3);

    bz_gp_object_destroy(object);
    try testing.expect(!bz_gp_object_is_valid(object));
    try testing.expect(bz_gp_component_is_valid(a));
    try testing.expect(bz_gp_component_is_valid(b));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_object(a));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_object(b));
    // The type list still owns them.
    try testing.expectEqual(@as(u32, 2), bz_gp_component_count_for_type(3));
}

test "counters follow live slots" {
    bz_gp_reset();
    const object = bz_gp_object_create();
    const component = bz_gp_component_create(object, 1);
    try testing.expectEqual(@as(u32, 1), bz_gp_object_count());
    try testing.expectEqual(@as(u32, 1), bz_gp_component_count());

    bz_gp_component_destroy(component);
    bz_gp_object_destroy(object);
    try testing.expectEqual(@as(u32, 0), bz_gp_object_count());
    try testing.expectEqual(@as(u32, 0), bz_gp_component_count());
}

test "invalid handles are rejected" {
    bz_gp_reset();
    try testing.expect(!bz_gp_object_is_valid(0));
    try testing.expectEqual(@as(u32, 0), bz_gp_object_component_count(0));
    try testing.expectEqual(@as(u32, 0), bz_gp_object_component_at(0, 0));
    try testing.expect(!bz_gp_object_add_component(0, 0));
    try testing.expect(!bz_gp_object_remove_component(0, 0));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_create(0xFFFF_FFFF, 0));
    try testing.expect(!bz_gp_component_is_valid(0));
    try testing.expectEqual(@as(u32, 0), bz_gp_component_at_type(1234, 0));
}
