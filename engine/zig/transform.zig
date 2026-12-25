// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig core of the Transform component, with the flat C ABI declared in
//! transform.h.
//!
//! This is a behaviour-preserving port of the math and bookkeeping part of
//! engine/src/engine/game_elements/transform.cpp: local/world position,
//! rotation and scale, the local transformation matrix and its rotation
//! matrix, the dirty flag, the parent/child links used for propagation,
//! world <-> local conversions and parent changes.
//!
//! Everything that needs the engine stays in the C++ shell: the GameObject
//! hierarchy of shared_ptr/weak_ptr, the Event<> objects, the MVP and normal
//! matrices and the public glm getters. The C++ Transform keeps the mirror
//! fields its getters return by reference and stores the opaque handle
//! returned here.
//!
//! Handles are opaque u32 values: the low 16 bits are a slot index and the high
//! 16 bits a generation. Destroying a transform bumps the generation, so an old
//! handle is rejected instead of resolving to the recycled slot. Handle 0 is
//! invalid and also means "no parent".
//!
//! The table is fixed-size and allocation free (no allocator crosses the C
//! ABI). Like the C++ original it is not thread safe.

const std = @import("std");
const math = @import("math.zig");

pub const BonesVec3 = math.BonesVec3;
pub const BonesQuat = math.BonesQuat;
pub const BonesMat4 = math.BonesMat4;

/// Row-major 3x3 rotation matrix, same layout as the C++ rotationMatrix[9]
/// member (column-major matrix flattened as column * 3 + row).
pub const BonesMat3 = extern struct { m: [9]f32 };

/// Called after a matrix update. The C++ shell uses it to trigger the
/// Transform's Event<> and refresh its mirror fields.
pub const UpdateCallback = *const fn (?*anyopaque) callconv(.c) void;

const slot_count = 1 << 16;
const child_entry_count = 1 << 18;

const index_mask: u32 = 0xFFFF;
const invalid_entry: u32 = 0xFFFF_FFFF;

const zero3 = BonesVec3{ .x = 0, .y = 0, .z = 0 };
const one3 = BonesVec3{ .x = 1, .y = 1, .z = 1 };
const identity_quat = BonesQuat{ .x = 0, .y = 0, .z = 0, .w = 1 };
const identity_mat4 = BonesMat4{ .m = .{
    1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 1, 0,
    0, 0, 0, 1,
} };

const Slot = struct {
    used: bool = false,
    generation: u16 = 1,

    parent: u32 = 0,
    first_child: u32 = invalid_entry,
    last_child: u32 = invalid_entry,
    child_count: u32 = 0,

    // World values (same layout as the C++ Vector3/Quaternion members).
    position: BonesVec3 = zero3,
    rotation_euler: BonesVec3 = zero3,
    rotation_quat: BonesQuat = identity_quat,
    scale: BonesVec3 = one3,

    // Local values.
    local_position: BonesVec3 = zero3,
    local_rotation_euler: BonesVec3 = zero3,
    local_rotation_quat: BonesQuat = identity_quat,
    local_scale: BonesVec3 = one3,

    matrix: BonesMat4 = identity_mat4,
    rotation_matrix: BonesMat3 = .{ .m = .{
        1, 0, 0,
        0, 1, 0,
        0, 0, 1,
    } },

    dirty: bool = true,

    update_cb: ?UpdateCallback = null,
    update_user: ?*anyopaque = null,
};

const ChildEntry = struct {
    child: u32 = 0,
    next: u32 = invalid_entry,
};

var slots: [slot_count]Slot = @splat(.{});
var slot_next: usize = 0;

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

fn getSlot(handle: u32) ?*Slot {
    if (handle == 0) return null;
    const index = handleIndex(handle);
    if (index >= slots.len) return null;
    const slot = &slots[index];
    if (!slot.used or slot.generation != handleGeneration(handle)) return null;
    return slot;
}

fn allocSlot() ?u32 {
    var offset: usize = 0;
    while (offset < slots.len) : (offset += 1) {
        const index = (slot_next + offset) % slots.len;
        const slot = &slots[index];
        if (slot.used) continue;
        slot_next = (index + 1) % slots.len;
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
    var current = getSlot(node) orelse return false;
    var parent = current.parent;
    while (parent != 0) {
        if (parent == ancestor) return true;
        current = getSlot(parent) orelse return false;
        parent = current.parent;
    }
    return false;
}

fn unlinkChild(parent_handle: u32, parent: *Slot, child_handle: u32) bool {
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
            if (getSlot(child_handle)) |child| {
                if (child.parent == parent_handle) child.parent = 0;
            }
            return true;
        }
        previous = current;
        current = next;
    }
    return false;
}

fn destroyChildren(slot: *Slot, handle: u32) void {
    var current = slot.first_child;
    while (current != invalid_entry) {
        const next = child_entries[current].next;
        const child_handle = child_entries[current].child;
        if (getSlot(child_handle)) |child| {
            if (child.parent == handle) child.parent = 0;
        }
        freeChildEntry(current);
        current = next;
    }
    slot.first_child = invalid_entry;
    slot.last_child = invalid_entry;
    slot.child_count = 0;
}

pub export fn bz_transform_create() u32 {
    return allocSlot() orelse 0;
}

pub export fn bz_transform_destroy(handle: u32) void {
    const slot = getSlot(handle) orelse return;

    if (slot.parent != 0) {
        if (getSlot(slot.parent)) |parent| {
            _ = unlinkChild(slot.parent, parent, handle);
        }
        slot.parent = 0;
    }

    destroyChildren(slot, handle);

    slot.used = false;
    slot.generation = bumpGeneration(slot.generation);
    slot.update_cb = null;
    slot.update_user = null;
}

pub export fn bz_transform_is_valid(handle: u32) bool {
    return getSlot(handle) != null;
}

pub export fn bz_transform_set_update_callback(handle: u32, cb: ?UpdateCallback, user: ?*anyopaque) void {
    const slot = getSlot(handle) orelse return;
    slot.update_cb = cb;
    slot.update_user = user;
}

pub export fn bz_transform_get_parent(handle: u32) u32 {
    const slot = getSlot(handle) orelse return 0;
    return slot.parent;
}

/// Append child to parent (or move it to the end when it already is a child).
/// Returns false for invalid handles, self-parenting and cycles.
pub export fn bz_transform_set_parent(parent_handle: u32, child_handle: u32) bool {
    // Handle 0 means "no parent": detach instead.
    if (parent_handle == 0) return bz_transform_detach(child_handle);
    const parent = getSlot(parent_handle) orelse return false;
    const child = getSlot(child_handle) orelse return false;
    if (parent_handle == child_handle) return false;
    if (isAncestor(child_handle, parent_handle)) return false;

    // Reserve before detaching so a full pool never loses the old parent link.
    const entry = allocChildEntry() orelse return false;

    if (child.parent != 0) {
        if (getSlot(child.parent)) |old_parent| {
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

pub export fn bz_transform_detach(handle: u32) bool {
    const slot = getSlot(handle) orelse return false;
    if (slot.parent == 0) return false;
    const parent_handle = slot.parent;
    const parent = getSlot(parent_handle) orelse return false;
    return unlinkChild(parent_handle, parent, handle);
}

pub export fn bz_transform_get_child_count(handle: u32) u32 {
    const slot = getSlot(handle) orelse return 0;
    return slot.child_count;
}

pub export fn bz_transform_get_child(handle: u32, index: u32) u32 {
    const slot = getSlot(handle) orelse return 0;
    if (index >= slot.child_count) return 0;
    var current = slot.first_child;
    var i: u32 = 0;
    while (current != invalid_entry) : (i += 1) {
        if (i == index) return child_entries[current].child;
        current = child_entries[current].next;
    }
    return 0;
}

// ------------------------------------------------------------------ helpers

fn vec3Eq(a: BonesVec3, b: BonesVec3) bool {
    return a.x == b.x and a.y == b.y and a.z == b.z;
}

fn quatEq(a: BonesQuat, b: BonesQuat) bool {
    return a.x == b.x and a.y == b.y and a.z == b.z and a.w == b.w;
}

fn hasInvalid(v: BonesVec3) bool {
    return std.math.isNan(v.x) or std.math.isNan(v.y) or std.math.isNan(v.z) or
        std.math.isInf(v.x) or std.math.isInf(v.y) or std.math.isInf(v.z);
}

fn quatToEuler(q: BonesQuat) BonesVec3 {
    return math.bones_quat_to_euler(q);
}

fn quatFromEuler(e: BonesVec3) BonesQuat {
    return math.bones_quat_euler(e.x, e.y, e.z);
}

/// Engine quaternion -> glm rotation matrix, matching
/// glm::toMat4(glm::quat(q.w, q.x, -q.y, -q.z)).
fn mat4FromEngineQuat(q: BonesQuat) BonesMat4 {
    return math.bones_mat4_from_quat(.{ .x = q.x, .y = -q.y, .z = -q.z, .w = q.w });
}

/// glm::quat(vec3 euler) (Euler angles in radians, XYZ order).
fn glmQuatFromEulerRadians(e: BonesVec3) BonesQuat {
    const c = BonesVec3{ .x = @cos(e.x * 0.5), .y = @cos(e.y * 0.5), .z = @cos(e.z * 0.5) };
    const s = BonesVec3{ .x = @sin(e.x * 0.5), .y = @sin(e.y * 0.5), .z = @sin(e.z * 0.5) };
    return .{
        .w = c.x * c.y * c.z + s.x * s.y * s.z,
        .x = s.x * c.y * c.z - c.x * s.y * s.z,
        .y = c.x * s.y * c.z + s.x * c.y * s.z,
        .z = c.x * c.y * s.z - s.x * s.y * c.z,
    };
}

/// glm::extractEulerAngleYXZ: returns (t1, t2, t3) in radians.
fn extractEulerAngleYXZ(m: BonesMat4) [3]f32 {
    const t1 = std.math.atan2(m.m[8], m.m[10]);
    const c2 = std.math.sqrt(m.m[1] * m.m[1] + m.m[5] * m.m[5]);
    const t2 = std.math.atan2(-m.m[9], c2);
    const s1 = @sin(t1);
    const c1 = @cos(t1);
    const t3 = std.math.atan2(s1 * m.m[6] - c1 * m.m[4], c1 * m.m[0] - s1 * m.m[2]);
    return .{ t1, t2, t3 };
}

const deg_to_rad: f32 = math.PI / 180.0;
const rad_to_deg: f32 = 180.0 / math.PI;

fn syncRotationMatrix(slot: *Slot) void {
    var i: usize = 0;
    while (i < 3) : (i += 1) {
        var j: usize = 0;
        while (j < 3) : (j += 1) {
            slot.rotation_matrix.m[i * 3 + j] = slot.matrix.m[i * 4 + j];
        }
    }
}

fn getLocalPositionFromMatrices(child_matrix: BonesMat4, parent_matrix: BonesMat4) BonesVec3 {
    const parent_inverse = math.bones_mat4_inverse(parent_matrix);
    const child_local = math.bones_mat4_multiply(parent_inverse, child_matrix);
    return .{ .x = -child_local.m[12], .y = child_local.m[13], .z = child_local.m[14] };
}

fn getLocalRotationFromWorldRotations(child_world: BonesVec3, parent_world: BonesVec3) BonesVec3 {
    const parent_euler = BonesVec3{
        .x = parent_world.z * deg_to_rad,
        .y = parent_world.x * deg_to_rad,
        .z = parent_world.y * deg_to_rad,
    };
    const child_euler = BonesVec3{
        .x = child_world.z * deg_to_rad,
        .y = child_world.x * deg_to_rad,
        .z = child_world.y * deg_to_rad,
    };

    const quat_parent = glmQuatFromEulerRadians(parent_euler);
    const quat_child = glmQuatFromEulerRadians(child_euler);
    const relative = math.bones_quat_mul(math.bones_quat_inverse(quat_parent), quat_child);

    const tempx = -relative.x;
    const tempy = -relative.y;
    const tempz = -relative.z;
    const tempw = -relative.w;

    const shuffled = BonesQuat{ .x = tempy, .y = tempz, .z = tempx, .w = tempw };
    const mat = math.bones_mat4_from_quat(shuffled);
    const euler = extractEulerAngleYXZ(mat);
    return .{ .x = euler[1] * rad_to_deg, .y = euler[0] * rad_to_deg, .z = euler[2] * rad_to_deg };
}

// ------------------------------------------------------- internal updates ==

fn updateWorldPosition(slot: *Slot) void {
    if (slot.parent == 0) {
        slot.position = slot.local_position;
        return;
    }
    const parent = getSlot(slot.parent) orelse {
        slot.position = slot.local_position;
        return;
    };

    const parent_position = parent.position;
    const parent_scale = parent.scale;
    const local = slot.local_position;

    const scaled_local = [3]f32{
        local.x * parent_scale.x,
        -(local.y * parent_scale.y),
        -(local.z * parent_scale.z),
    };

    var after_rotation: [3]f32 = .{ 0, 0, 0 };
    var i: usize = 0;
    while (i < 3) : (i += 1) {
        var j: usize = 0;
        while (j < 3) : (j += 1) {
            after_rotation[j] += scaled_local[i] * parent.rotation_matrix.m[i * 3 + j];
        }
    }

    slot.position = .{
        .x = after_rotation[0] + parent_position.x,
        .y = -after_rotation[1] + parent_position.y,
        .z = -after_rotation[2] + parent_position.z,
    };
}

fn updateWorldRotation(slot: *Slot) void {
    if (slot.parent == 0) {
        slot.rotation_quat = slot.local_rotation_quat;
        slot.rotation_euler = quatToEuler(slot.rotation_quat);
        slot.local_rotation_euler = slot.rotation_euler;
        return;
    }
    const parent = getSlot(slot.parent) orelse return;
    const global = math.bones_quat_mul(parent.rotation_quat, slot.local_rotation_quat);
    slot.rotation_euler = quatToEuler(global);
    slot.rotation_quat = global;
}

fn updateWorldScale(slot: *Slot) void {
    if (getSlot(slot.parent)) |parent| {
        slot.scale = math.bones_vec3_mul(parent.scale, slot.local_scale);
    } else {
        slot.scale = slot.local_scale;
    }
}

fn updateTransformationMatrix(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    if (!slot.dirty) return;

    slot.dirty = false;
    var m = math.bones_mat4_identity();

    if (slot.position.x != 0.0 or slot.position.y != 0.0 or slot.position.z != 0.0) {
        m = math.bones_mat4_translate(m, .{ .x = -slot.position.x, .y = slot.position.y, .z = slot.position.z });
    }

    const rotation_matrix = mat4FromEngineQuat(slot.rotation_quat);
    m = math.bones_mat4_multiply(m, rotation_matrix);
    slot.matrix = m;
    syncRotationMatrix(slot);

    m = math.bones_mat4_scale(m, slot.scale);
    slot.matrix = m;

    if (slot.update_cb) |cb| cb(slot.update_user);
}

fn setChildrenWorldPositions(handle: u32) void {
    updateTransformationMatrix(handle);

    const slot = getSlot(handle) orelse return;
    var current = slot.first_child;
    while (current != invalid_entry) {
        const next = child_entries[current].next;
        const child_handle = child_entries[current].child;
        if (getSlot(child_handle)) |child| {
            child.dirty = true;
            updateWorldValues(child_handle);
        }
        current = next;
    }
}

fn updateWorldValues(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    updateWorldPosition(slot);
    updateWorldRotation(slot);
    updateWorldScale(slot);
    setChildrenWorldPositions(handle);
}

// ---------------------------------------------------------------- ABI =====

pub export fn bz_transform_set_dirty(handle: u32, dirty: bool) void {
    const slot = getSlot(handle) orelse return;
    slot.dirty = dirty;
}

pub export fn bz_transform_get_dirty(handle: u32) bool {
    const slot = getSlot(handle) orelse return false;
    return slot.dirty;
}

pub export fn bz_transform_get_local_position(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return zero3;
    return slot.local_position;
}

pub export fn bz_transform_get_position(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return zero3;
    return slot.position;
}

pub export fn bz_transform_get_local_rotation(handle: u32) BonesQuat {
    const slot = getSlot(handle) orelse return identity_quat;
    return slot.local_rotation_quat;
}

pub export fn bz_transform_get_rotation(handle: u32) BonesQuat {
    const slot = getSlot(handle) orelse return identity_quat;
    return slot.rotation_quat;
}

pub export fn bz_transform_get_local_euler(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return zero3;
    return slot.local_rotation_euler;
}

pub export fn bz_transform_get_euler(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return zero3;
    return slot.rotation_euler;
}

pub export fn bz_transform_get_local_scale(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return one3;
    return slot.local_scale;
}

pub export fn bz_transform_get_scale(handle: u32) BonesVec3 {
    const slot = getSlot(handle) orelse return one3;
    return slot.scale;
}

pub export fn bz_transform_get_matrix(handle: u32) BonesMat4 {
    const slot = getSlot(handle) orelse return identity_mat4;
    return slot.matrix;
}

pub export fn bz_transform_get_rotation_matrix(handle: u32) BonesMat3 {
    const slot = getSlot(handle) orelse return .{ .m = .{ 1, 0, 0, 0, 1, 0, 0, 0, 1 } };
    return slot.rotation_matrix;
}

pub export fn bz_transform_set_local_position(handle: u32, value: BonesVec3) void {
    const slot = getSlot(handle) orelse return;
    if (hasInvalid(value)) return;
    if (slot.parent == 0) {
        setPosition(handle, value);
        return;
    }
    if (vec3Eq(value, slot.local_position)) return;
    slot.dirty = true;
    slot.local_position = value;
    updateWorldValues(handle);
}

fn setPosition(handle: u32, value: BonesVec3) void {
    const slot = getSlot(handle) orelse return;
    if (hasInvalid(value)) return;
    if (!vec3Eq(value, slot.position)) {
        slot.dirty = true;
    } else {
        return;
    }
    slot.position = value;

    if (slot.parent == 0) {
        slot.local_position = value;
        setChildrenWorldPositions(handle);
    } else {
        setChildrenWorldPositions(handle);
        if (getSlot(slot.parent)) |parent| {
            var local = getLocalPositionFromMatrices(slot.matrix, parent.matrix);
            if (hasInvalid(local)) local = zero3;
            slot.local_position = local;
        }
    }
}

pub export fn bz_transform_set_position(handle: u32, value: BonesVec3) void {
    setPosition(handle, value);
}

pub export fn bz_transform_set_local_euler(handle: u32, value: BonesVec3) void {
    const slot = getSlot(handle) orelse return;
    if (hasInvalid(value)) return;
    if (slot.parent == 0) {
        setEuler(handle, value);
        return;
    }
    if (vec3Eq(value, slot.local_rotation_euler)) return;
    slot.dirty = true;
    slot.local_rotation_euler = value;
    slot.local_rotation_quat = quatFromEuler(value);
    updateWorldValues(handle);
}

fn setEuler(handle: u32, value: BonesVec3) void {
    const slot = getSlot(handle) orelse return;
    if (hasInvalid(value)) return;
    if (vec3Eq(value, slot.rotation_euler)) return;
    slot.dirty = true;
    slot.rotation_euler = value;
    slot.rotation_quat = quatFromEuler(value);

    if (slot.parent == 0) {
        slot.local_rotation_euler = value;
        slot.local_rotation_quat = slot.rotation_quat;
        setChildrenWorldPositions(handle);
    } else {
        setChildrenWorldPositions(handle);
        if (getSlot(slot.parent)) |parent| {
            slot.local_rotation_euler = getLocalRotationFromWorldRotations(slot.rotation_euler, parent.rotation_euler);
            slot.local_rotation_quat = quatFromEuler(slot.local_rotation_euler);
        }
    }
}

pub export fn bz_transform_set_euler(handle: u32, value: BonesVec3) void {
    setEuler(handle, value);
}

pub export fn bz_transform_set_local_rotation(handle: u32, value: BonesQuat) void {
    const slot = getSlot(handle) orelse return;
    if (slot.parent == 0) {
        setRotation(handle, value);
        return;
    }
    if (quatEq(value, slot.local_rotation_quat)) return;
    slot.dirty = true;
    slot.local_rotation_euler = quatToEuler(value);
    slot.local_rotation_quat = value;
    updateWorldValues(handle);
}

fn setRotation(handle: u32, value: BonesQuat) void {
    const slot = getSlot(handle) orelse return;
    if (quatEq(value, slot.rotation_quat)) return;
    slot.dirty = true;
    slot.rotation_euler = quatToEuler(value);
    slot.rotation_quat = value;

    if (slot.parent == 0) {
        slot.local_rotation_euler = quatToEuler(value);
        slot.local_rotation_quat = value;
        setChildrenWorldPositions(handle);
    } else {
        setChildrenWorldPositions(handle);
        if (getSlot(slot.parent)) |parent| {
            slot.local_rotation_euler = getLocalRotationFromWorldRotations(slot.rotation_euler, parent.rotation_euler);
            slot.local_rotation_quat = quatFromEuler(slot.local_rotation_euler);
        }
    }
}

pub export fn bz_transform_set_rotation(handle: u32, value: BonesQuat) void {
    setRotation(handle, value);
}

pub export fn bz_transform_set_local_scale(handle: u32, value: BonesVec3) void {
    const slot = getSlot(handle) orelse return;
    if (hasInvalid(value)) return;
    slot.dirty = true;
    slot.local_scale = value;
    updateWorldValues(handle);
}

pub export fn bz_transform_set_matrix(handle: u32, matrix: BonesMat4) void {
    const slot = getSlot(handle) orelse return;
    slot.dirty = false;
    slot.matrix = matrix;
    syncRotationMatrix(slot);

    slot.position = .{ .x = -matrix.m[12], .y = matrix.m[13], .z = matrix.m[14] };

    const glm_rot = math.bones_mat4_to_quat(matrix);
    slot.rotation_quat = math.bones_quat_make(glm_rot.x, -glm_rot.y, -glm_rot.z, glm_rot.w);
    slot.rotation_euler = quatToEuler(slot.rotation_quat);

    slot.matrix = math.bones_mat4_scale(slot.matrix, slot.scale);

    if (slot.parent == 0) {
        slot.local_position = slot.position;
        slot.local_rotation_euler = quatToEuler(slot.rotation_quat);
        slot.local_rotation_quat = slot.rotation_quat;
        setChildrenWorldPositions(handle);
    } else {
        setChildrenWorldPositions(handle);
        if (getSlot(slot.parent)) |parent| {
            var local = getLocalPositionFromMatrices(slot.matrix, parent.matrix);
            if (hasInvalid(local)) local = zero3;
            slot.local_position = local;
            slot.local_rotation_euler = getLocalRotationFromWorldRotations(slot.rotation_euler, parent.rotation_euler);
            slot.local_rotation_quat = quatFromEuler(slot.local_rotation_euler);
        }
    }
}

pub export fn bz_transform_on_parent_changed(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    if (getSlot(slot.parent)) |parent| {
        slot.local_scale = math.bones_vec3_div(slot.scale, parent.scale);
        slot.local_rotation_euler = getLocalRotationFromWorldRotations(slot.rotation_euler, parent.rotation_euler);
        slot.local_rotation_quat = quatFromEuler(slot.local_rotation_euler);
        slot.local_position = getLocalPositionFromMatrices(slot.matrix, parent.matrix);
    } else {
        slot.local_position = slot.position;
        slot.local_rotation_euler = slot.rotation_euler;
        slot.local_rotation_quat = slot.rotation_quat;
        slot.local_scale = slot.scale;
    }
}

pub export fn bz_transform_update_matrix(handle: u32) void {
    updateTransformationMatrix(handle);
}

pub export fn bz_transform_update_world(handle: u32) void {
    updateWorldValues(handle);
}

pub export fn bz_transform_update_world_position(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    updateWorldPosition(slot);
}

pub export fn bz_transform_update_world_rotation(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    updateWorldRotation(slot);
}

pub export fn bz_transform_update_world_scale(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    updateWorldScale(slot);
}

pub export fn bz_transform_set_children_world_positions(handle: u32) void {
    setChildrenWorldPositions(handle);
}

pub export fn bz_transform_get_local_position_from_matrices(child: BonesMat4, parent: BonesMat4) BonesVec3 {
    return getLocalPositionFromMatrices(child, parent);
}

pub export fn bz_transform_get_local_rotation_from_world_rotations(child_world: BonesVec3, parent_world: BonesVec3) BonesVec3 {
    return getLocalRotationFromWorldRotations(child_world, parent_world);
}

pub export fn bz_transform_update_local_rotation(handle: u32) void {
    const slot = getSlot(handle) orelse return;
    slot.local_rotation_euler = quatToEuler(slot.local_rotation_quat);
}

// --------------------------------------------------------------- tests ===

const testing = std.testing;

fn expectVec3(expected: BonesVec3, actual: BonesVec3, tol: f32) !void {
    try testing.expectApproxEqAbs(expected.x, actual.x, tol);
    try testing.expectApproxEqAbs(expected.y, actual.y, tol);
    try testing.expectApproxEqAbs(expected.z, actual.z, tol);
}

fn link(child: u32, parent: u32) void {
    std.debug.assert(bz_transform_set_parent(parent, child));
    bz_transform_on_parent_changed(child);
}

test "chained local to world position (parent, child, grandchild)" {
    const root = bz_transform_create();
    const child = bz_transform_create();
    const grand = bz_transform_create();
    defer bz_transform_destroy(grand);
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(root);

    link(child, root);
    link(grand, child);

    bz_transform_set_local_position(root, .{ .x = 10, .y = 0, .z = 0 });
    try expectVec3(.{ .x = 10, .y = 0, .z = 0 }, bz_transform_get_position(child), 1e-5);
    try expectVec3(.{ .x = 10, .y = 0, .z = 0 }, bz_transform_get_position(grand), 1e-5);

    bz_transform_set_local_position(child, .{ .x = 5, .y = 0, .z = 0 });
    try expectVec3(.{ .x = 15, .y = 0, .z = 0 }, bz_transform_get_position(grand), 1e-5);

    bz_transform_set_local_position(grand, .{ .x = 0, .y = 2, .z = 0 });
    try expectVec3(.{ .x = 15, .y = 2, .z = 0 }, bz_transform_get_position(grand), 1e-5);
}

test "moving the parent updates the children on the next update" {
    const root = bz_transform_create();
    const child = bz_transform_create();
    const grand = bz_transform_create();
    defer bz_transform_destroy(grand);
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(root);

    link(child, root);
    link(grand, child);

    bz_transform_set_local_position(child, .{ .x = 1, .y = 0, .z = 0 });
    bz_transform_set_local_position(grand, .{ .x = 1, .y = 0, .z = 0 });
    try expectVec3(.{ .x = 2, .y = 0, .z = 0 }, bz_transform_get_position(grand), 1e-5);

    // The matrix of a child is rebuilt when the parent moves.
    bz_transform_set_local_position(root, .{ .x = 10, .y = 0, .z = 0 });
    try expectVec3(.{ .x = 12, .y = 0, .z = 0 }, bz_transform_get_position(grand), 1e-5);
    const grand_matrix = bz_transform_get_matrix(grand);
    try testing.expectApproxEqAbs(@as(f32, -12), grand_matrix.m[12], 1e-5);
}

test "parent change recomputes the local values from the world values" {
    const a = bz_transform_create();
    const b = bz_transform_create();
    const child = bz_transform_create();
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(b);
    defer bz_transform_destroy(a);

    link(child, a);
    bz_transform_set_local_position(a, .{ .x = 10, .y = 0, .z = 0 });
    bz_transform_set_local_position(child, .{ .x = 1, .y = 0, .z = 0 });
    try expectVec3(.{ .x = 11, .y = 0, .z = 0 }, bz_transform_get_position(child), 1e-5);

    bz_transform_set_local_position(b, .{ .x = 0, .y = 5, .z = 0 });
    link(child, b);

    // The world position is kept, the local position is recomputed.
    try expectVec3(.{ .x = 11, .y = 0, .z = 0 }, bz_transform_get_position(child), 1e-5);
    try expectVec3(.{ .x = 11, .y = -5, .z = 0 }, bz_transform_get_local_position(child), 1e-5);
}

test "world position setter recomputes the local position" {
    const parent = bz_transform_create();
    const child = bz_transform_create();
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(parent);

    link(child, parent);
    bz_transform_set_local_position(parent, .{ .x = 10, .y = 20, .z = 30 });
    bz_transform_set_position(child, .{ .x = 4, .y = 5, .z = 6 });

    try expectVec3(.{ .x = 4, .y = 5, .z = 6 }, bz_transform_get_position(child), 1e-5);
    try expectVec3(.{ .x = -6, .y = -15, .z = -24 }, bz_transform_get_local_position(child), 1e-5);
}

test "rotation and scale propagate through the hierarchy" {
    const parent = bz_transform_create();
    const child = bz_transform_create();
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(parent);

    link(child, parent);
    bz_transform_set_local_scale(parent, .{ .x = 2, .y = 3, .z = 4 });
    bz_transform_set_local_scale(child, .{ .x = 2, .y = 3, .z = 4 });
    try expectVec3(.{ .x = 4, .y = 9, .z = 16 }, bz_transform_get_scale(child), 1e-5);

    bz_transform_set_local_euler(parent, .{ .x = 0, .y = 90, .z = 0 });
    bz_transform_set_local_euler(child, .{ .x = 0, .y = 0, .z = 0 });
    const expected = math.bones_quat_mul(bz_transform_get_rotation(parent), bz_transform_get_local_rotation(child));
    const actual = bz_transform_get_rotation(child);
    try testing.expectApproxEqAbs(expected.x, actual.x, 1e-5);
    try testing.expectApproxEqAbs(expected.y, actual.y, 1e-5);
    try testing.expectApproxEqAbs(expected.z, actual.z, 1e-5);
    try testing.expectApproxEqAbs(expected.w, actual.w, 1e-5);
}

test "local euler matches the C++ unit test values" {
    const parent = bz_transform_create();
    const child = bz_transform_create();
    defer bz_transform_destroy(child);
    defer bz_transform_destroy(parent);

    link(child, parent);
    bz_transform_set_euler(parent, .{ .x = 10, .y = 20, .z = 30 });
    bz_transform_set_euler(child, .{ .x = 10, .y = 20, .z = 30 });
    try expectVec3(.{ .x = 0, .y = 0, .z = 0 }, bz_transform_get_local_euler(child), 1e-3);

    bz_transform_set_local_euler(child, .{ .x = 10, .y = 20, .z = 30 });
    try expectVec3(.{ .x = 8.21814728, .y = 42.4855080, .z = 61.8378067 }, bz_transform_get_euler(child), 1e-3);
    try expectVec3(.{ .x = 10, .y = 20, .z = 30 }, bz_transform_get_local_euler(child), 1e-3);
}

test "invalid handles are rejected" {
    const handle = bz_transform_create();
    try testing.expect(bz_transform_is_valid(handle));
    bz_transform_destroy(handle);
    try testing.expect(!bz_transform_is_valid(handle));
    try testing.expectEqual(@as(u32, 0), bz_transform_get_parent(handle));
}

test "C ABI layout" {
    try testing.expectEqual(@as(usize, 12), @sizeOf(BonesVec3));
    try testing.expectEqual(@as(usize, 16), @sizeOf(BonesQuat));
    try testing.expectEqual(@as(usize, 36), @sizeOf(BonesMat3));
    try testing.expectEqual(@as(usize, 64), @sizeOf(BonesMat4));
}
