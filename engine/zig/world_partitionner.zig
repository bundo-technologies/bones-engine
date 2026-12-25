// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig world-partition core for Bones Engine, with the flat C ABI declared in
//! world_partitionner.h.
//!
//! Two independent pieces of engine/src/engine/world_partitionner are ported:
//!
//! * the pure geometry (cube/sphere intersection and the cube enumeration used
//!   to find the chunks a bounding sphere touches);
//! * the spatial index itself, as a generic (x, y, z) -> u64 open-addressing
//!   table on caller-provided entries. The C++ side stores its Chunk pointers
//!   as payloads, so the index stays independent of Light/MeshRenderer.
//!
//! The C++ WorldPartitionner keeps the Chunk contents (Light*, MeshRenderer*),
//! the mesh/light updates and the editor gizmos, because those depend on the
//! scene graph and GPU types.

const std = @import("std");

// ---------------------------------------------------------------- types

pub const BzVec3 = extern struct { x: f32, y: f32, z: f32 };

pub const BZ_WP_ENTRY_EMPTY: u32 = 0;
pub const BZ_WP_ENTRY_USED: u32 = 1;
pub const BZ_WP_ENTRY_TOMBSTONE: u32 = 2;

pub const BzWpEntry = extern struct {
    x: i32,
    y: i32,
    z: i32,
    state: u32,
    payload: u64,
};

pub const BzWpTree = extern struct {
    entries: [*c]BzWpEntry,
    capacity: u32,
    count: u32,
    tombstones: u32,
};

// ------------------------------------------------------------ geometry

fn cubeIntersectsSphereImpl(cube_min: BzVec3, cube_size: i32, sphere_center: BzVec3, sphere_radius: f32) bool {
    var dmin: f32 = 0.0;
    const radius_squared = sphere_radius * sphere_radius;
    const size: f32 = @floatFromInt(cube_size);

    const mins = [3]f32{ cube_min.x, cube_min.y, cube_min.z };
    const centers = [3]f32{ sphere_center.x, sphere_center.y, sphere_center.z };

    for (0..3) |i| {
        const cube_min_coord = mins[i];
        const cube_max_coord = cube_min_coord + size;
        const sphere_coord = centers[i];

        if (sphere_coord < cube_min_coord) {
            const diff = sphere_coord - cube_min_coord;
            dmin += diff * diff;
        } else if (sphere_coord > cube_max_coord) {
            const diff = sphere_coord - cube_max_coord;
            dmin += diff * diff;
        }

        if (dmin > radius_squared) return false;
    }

    return dmin <= radius_squared;
}

pub export fn bz_wp_cube_intersects_sphere(cube_min: BzVec3, cube_size: i32, sphere_center: BzVec3, sphere_radius: f32) bool {
    return cubeIntersectsSphereImpl(cube_min, cube_size, sphere_center, sphere_radius);
}

/// Walks every cube of the grid that can be touched by the sphere. Returns
/// early for absurd ranges, exactly like the C++ helper (a guard against very
/// large meshes). The caller's visitor receives the cube min corner.
fn walkCubes(pos: BzVec3, r: f32, cube_size: i32, ctx: anytype, comptime visit: fn (@TypeOf(ctx), BzVec3) void) void {
    if (cube_size <= 0) return;

    const size: f32 = @floatFromInt(cube_size);
    const min_cube = BzVec3{
        .x = @floor((pos.x - r) / size) * size,
        .y = @floor((pos.y - r) / size) * size,
        .z = @floor((pos.z - r) / size) * size,
    };
    const max_cube = BzVec3{
        .x = @floor((pos.x + r) / size) * size,
        .y = @floor((pos.y + r) / size) * size,
        .z = @floor((pos.z + r) / size) * size,
    };

    if (max_cube.x - min_cube.x >= 1000 or max_cube.y - min_cube.y >= 1000 or max_cube.z - min_cube.z >= 1000) return;

    const x_count: i32 = @intFromFloat((max_cube.x - min_cube.x) / size);
    const y_count: i32 = @intFromFloat((max_cube.y - min_cube.y) / size);
    const z_count: i32 = @intFromFloat((max_cube.z - min_cube.z) / size);
    if (x_count < 0 or y_count < 0 or z_count < 0) return;

    var xi: i32 = 0;
    while (xi <= x_count) : (xi += 1) {
        const x = min_cube.x + @as(f32, @floatFromInt(xi)) * size;
        var yi: i32 = 0;
        while (yi <= y_count) : (yi += 1) {
            const y = min_cube.y + @as(f32, @floatFromInt(yi)) * size;
            var zi: i32 = 0;
            while (zi <= z_count) : (zi += 1) {
                const z = min_cube.z + @as(f32, @floatFromInt(zi)) * size;
                const cube_min = BzVec3{ .x = x, .y = y, .z = z };
                if (cubeIntersectsSphereImpl(cube_min, cube_size, pos, r)) visit(ctx, cube_min);
            }
        }
    }
}

const CubeListContext = struct {
    out: ?[*]BzVec3,
    capacity: u32,
    total: u32,
};

fn visitCubeToList(ctx: *CubeListContext, cube: BzVec3) void {
    if (ctx.out) |out| {
        if (ctx.total < ctx.capacity) out[ctx.total] = cube;
    }
    ctx.total += 1;
}

/// Returns the number of cubes intersected by the sphere and writes up to
/// out_capacity of them (min corners) to out. out may be NULL to only count.
pub export fn bz_wp_cubes_intersected_by_sphere(pos: BzVec3, r: f32, cube_size: i32, out: ?[*]BzVec3, out_capacity: u32) u32 {
    var ctx = CubeListContext{ .out = out, .capacity = out_capacity, .total = 0 };
    walkCubes(pos, r, cube_size, &ctx, visitCubeToList);
    return ctx.total;
}

// ------------------------------------------------------------ spatial index

fn hashKey(x: i32, y: i32, z: i32) u64 {
    var h: u64 = @as(u64, @as(u32, @bitCast(x))) *% 0x9E3779B185EBCA87;
    h ^= @as(u64, @as(u32, @bitCast(y))) *% 0xC2B2AE3D27D4EB4F;
    h ^= @as(u64, @as(u32, @bitCast(z))) *% 0x165667B19E3779F9;
    h ^= h >> 29;
    h *%= 0x85EBCA77C2B2AE63;
    h ^= h >> 32;
    return h;
}

fn findSlot(tree: *const BzWpTree, x: i32, y: i32, z: i32) ?u32 {
    if (tree.entries == null or tree.capacity == 0) return null;

    var index: u32 = @intCast(hashKey(x, y, z) % tree.capacity);
    var probes: u32 = 0;
    while (probes < tree.capacity) : (probes += 1) {
        const entry = &tree.entries[index];
        if (entry.state == BZ_WP_ENTRY_EMPTY) return null;
        if (entry.state == BZ_WP_ENTRY_USED and entry.x == x and entry.y == y and entry.z == z) return index;
        index = (index + 1) % tree.capacity;
    }
    return null;
}

pub export fn bz_wp_tree_init(tree: *BzWpTree, entries: [*c]BzWpEntry, capacity: u32) void {
    tree.entries = entries;
    tree.capacity = capacity;
    tree.count = 0;
    tree.tombstones = 0;
    if (entries != null) {
        var i: u32 = 0;
        while (i < capacity) : (i += 1) {
            entries[i] = .{ .x = 0, .y = 0, .z = 0, .state = BZ_WP_ENTRY_EMPTY, .payload = 0 };
        }
    }
}

pub export fn bz_wp_tree_clear(tree: *BzWpTree) void {
    if (tree.entries != null) {
        var i: u32 = 0;
        while (i < tree.capacity) : (i += 1) {
            tree.entries[i] = .{ .x = 0, .y = 0, .z = 0, .state = BZ_WP_ENTRY_EMPTY, .payload = 0 };
        }
    }
    tree.count = 0;
    tree.tombstones = 0;
}

/// Inserts or replaces the payload of a key. Returns false when the table is
/// full. Payload 0 is reserved for "not found" by bz_wp_tree_get.
pub export fn bz_wp_tree_insert(tree: *BzWpTree, x: i32, y: i32, z: i32, payload: u64) bool {
    if (tree.entries == null or tree.capacity == 0) return false;

    var index: u32 = @intCast(hashKey(x, y, z) % tree.capacity);
    var first_tombstone: ?u32 = null;
    var probes: u32 = 0;
    while (probes < tree.capacity) : (probes += 1) {
        const entry = &tree.entries[index];
        if (entry.state == BZ_WP_ENTRY_EMPTY) {
            const target = first_tombstone orelse index;
            const target_entry = &tree.entries[target];
            target_entry.* = .{ .x = x, .y = y, .z = z, .state = BZ_WP_ENTRY_USED, .payload = payload };
            tree.count += 1;
            if (first_tombstone != null) tree.tombstones -= 1;
            return true;
        }
        if (entry.state == BZ_WP_ENTRY_TOMBSTONE) {
            if (first_tombstone == null) first_tombstone = index;
        } else if (entry.x == x and entry.y == y and entry.z == z) {
            entry.payload = payload;
            return true;
        }
        index = (index + 1) % tree.capacity;
    }

    if (first_tombstone) |target| {
        tree.entries[target] = .{ .x = x, .y = y, .z = z, .state = BZ_WP_ENTRY_USED, .payload = payload };
        tree.count += 1;
        tree.tombstones -= 1;
        return true;
    }
    return false;
}

pub export fn bz_wp_tree_get(tree: *const BzWpTree, x: i32, y: i32, z: i32) u64 {
    const slot = findSlot(tree, x, y, z) orelse return 0;
    return tree.entries[slot].payload;
}

pub export fn bz_wp_tree_remove(tree: *BzWpTree, x: i32, y: i32, z: i32) bool {
    const slot = findSlot(tree, x, y, z) orelse return false;
    tree.entries[slot].state = BZ_WP_ENTRY_TOMBSTONE;
    tree.entries[slot].payload = 0;
    tree.count -= 1;
    tree.tombstones += 1;
    return true;
}

pub export fn bz_wp_tree_count(tree: *const BzWpTree) u32 {
    return tree.count;
}

/// Reads the used entry at slot index (0..capacity), for iteration.
pub export fn bz_wp_tree_entry_at(tree: *const BzWpTree, index: u32, x: *i32, y: *i32, z: *i32, payload: *u64) bool {
    if (tree.entries == null or index >= tree.capacity) return false;
    const entry = tree.entries[index];
    if (entry.state != BZ_WP_ENTRY_USED) return false;
    x.* = entry.x;
    y.* = entry.y;
    z.* = entry.z;
    payload.* = entry.payload;
    return true;
}

const QueryContext = struct {
    tree: *const BzWpTree,
    out: ?[*]u64,
    capacity: u32,
    total: u32,
    cube_size: i32,
};

fn visitCubeQuery(ctx: *QueryContext, cube: BzVec3) void {
    const cx: i32 = @intFromFloat(cube.x);
    const cy: i32 = @intFromFloat(cube.y);
    const cz: i32 = @intFromFloat(cube.z);
    const payload = bz_wp_tree_get(ctx.tree, @divTrunc(cx, ctx.cube_size), @divTrunc(cy, ctx.cube_size), @divTrunc(cz, ctx.cube_size));
    if (payload == 0) return;
    if (ctx.out) |out| {
        if (ctx.total < ctx.capacity) out[ctx.total] = payload;
    }
    ctx.total += 1;
}

/// Collects the payloads of the chunks touched by the sphere. Returns the
/// number of matches and writes up to out_capacity payloads to out.
pub export fn bz_wp_tree_query_sphere(tree: *const BzWpTree, pos: BzVec3, r: f32, cube_size: i32, out: ?[*]u64, out_capacity: u32) u32 {
    var ctx = QueryContext{ .tree = tree, .out = out, .capacity = out_capacity, .total = 0, .cube_size = cube_size };
    walkCubes(pos, r, cube_size, &ctx, visitCubeQuery);
    return ctx.total;
}

// --------------------------------------------------------------- tests

const testing = std.testing;

test "cube/sphere intersection" {
    const cube = BzVec3{ .x = 0, .y = 0, .z = 0 };
    // Center inside the cube.
    try testing.expect(bz_wp_cube_intersects_sphere(cube, 10, .{ .x = 5, .y = 5, .z = 5 }, 0.1));
    // Just outside a face but within the radius.
    try testing.expect(bz_wp_cube_intersects_sphere(cube, 10, .{ .x = 10.5, .y = 5, .z = 5 }, 1.0));
    // Too far away.
    try testing.expect(!bz_wp_cube_intersects_sphere(cube, 10, .{ .x = 20, .y = 0, .z = 0 }, 1.0));
    // Diagonal distance to the corner is sqrt(3): radius 1.74 reaches it, 1.7 does not.
    try testing.expect(bz_wp_cube_intersects_sphere(cube, 10, .{ .x = -1, .y = -1, .z = -1 }, 1.74));
    try testing.expect(!bz_wp_cube_intersects_sphere(cube, 10, .{ .x = -1, .y = -1, .z = -1 }, 1.7));
}

test "cube enumeration follows the sphere" {
    var cubes: [16]BzVec3 = undefined;

    // A small sphere inside one chunk.
    try testing.expectEqual(@as(u32, 1), bz_wp_cubes_intersected_by_sphere(.{ .x = 5, .y = 5, .z = 5 }, 1, 10, &cubes, cubes.len));
    try testing.expectEqual(BzVec3{ .x = 0, .y = 0, .z = 0 }, cubes[0]);

    // Crossing the x face touches both chunks.
    try testing.expectEqual(@as(u32, 2), bz_wp_cubes_intersected_by_sphere(.{ .x = 9.5, .y = 5, .z = 5 }, 1, 10, &cubes, cubes.len));

    // Count-only mode.
    try testing.expectEqual(@as(u32, 2), bz_wp_cubes_intersected_by_sphere(.{ .x = 9.5, .y = 5, .z = 5 }, 1, 10, null, 0));

    // The very large mesh guard refuses huge ranges.
    try testing.expectEqual(@as(u32, 0), bz_wp_cubes_intersected_by_sphere(.{ .x = 0, .y = 0, .z = 0 }, 10000, 10, &cubes, cubes.len));

    // Truncated output still reports the total.
    var one: [1]BzVec3 = undefined;
    try testing.expectEqual(@as(u32, 2), bz_wp_cubes_intersected_by_sphere(.{ .x = 9.5, .y = 5, .z = 5 }, 1, 10, &one, 1));
}

test "spatial index insert, replace, get and remove" {
    var entries: [16]BzWpEntry = undefined;
    var tree: BzWpTree = undefined;
    bz_wp_tree_init(&tree, &entries, 16);

    try testing.expectEqual(@as(u32, 0), bz_wp_tree_count(&tree));
    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 0, 42));
    try testing.expectEqual(@as(u64, 42), bz_wp_tree_get(&tree, 0, 0, 0));
    try testing.expectEqual(@as(u32, 1), bz_wp_tree_count(&tree));

    // Same key replaces.
    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 0, 43));
    try testing.expectEqual(@as(u64, 43), bz_wp_tree_get(&tree, 0, 0, 0));
    try testing.expectEqual(@as(u32, 1), bz_wp_tree_count(&tree));

    try testing.expect(bz_wp_tree_insert(&tree, 1, 0, 0, 7));
    try testing.expect(bz_wp_tree_insert(&tree, -3, 2, 5, 9));
    try testing.expectEqual(@as(u32, 3), bz_wp_tree_count(&tree));
    try testing.expectEqual(@as(u64, 0), bz_wp_tree_get(&tree, 4, 4, 4));

    try testing.expect(bz_wp_tree_remove(&tree, 0, 0, 0));
    try testing.expectEqual(@as(u64, 0), bz_wp_tree_get(&tree, 0, 0, 0));
    try testing.expectEqual(@as(u32, 2), bz_wp_tree_count(&tree));
    try testing.expect(!bz_wp_tree_remove(&tree, 0, 0, 0));

    // Tombstones are reused.
    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 0, 44));
    try testing.expectEqual(@as(u64, 44), bz_wp_tree_get(&tree, 0, 0, 0));
    try testing.expectEqual(@as(u32, 3), bz_wp_tree_count(&tree));

    bz_wp_tree_clear(&tree);
    try testing.expectEqual(@as(u32, 0), bz_wp_tree_count(&tree));
    try testing.expectEqual(@as(u64, 0), bz_wp_tree_get(&tree, 0, 0, 0));
}

test "spatial index iteration and full table" {
    var entries: [4]BzWpEntry = undefined;
    var tree: BzWpTree = undefined;
    bz_wp_tree_init(&tree, &entries, 4);

    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 0, 1));
    try testing.expect(bz_wp_tree_insert(&tree, 1, 0, 0, 2));
    try testing.expect(bz_wp_tree_insert(&tree, 0, 1, 0, 3));
    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 1, 4));
    // Full: no free slot and no tombstone.
    try testing.expect(!bz_wp_tree_insert(&tree, 2, 2, 2, 5));

    var seen: u32 = 0;
    var sum: u64 = 0;
    var i: u32 = 0;
    while (i < 4) : (i += 1) {
        var x: i32 = 0;
        var y: i32 = 0;
        var z: i32 = 0;
        var payload: u64 = 0;
        if (bz_wp_tree_entry_at(&tree, i, &x, &y, &z, &payload)) {
            seen += 1;
            sum += payload;
        }
    }
    try testing.expectEqual(@as(u32, 4), seen);
    try testing.expectEqual(@as(u64, 10), sum);
}

test "region query returns the chunks around the sphere" {
    var entries: [32]BzWpEntry = undefined;
    var tree: BzWpTree = undefined;
    bz_wp_tree_init(&tree, &entries, 32);

    try testing.expect(bz_wp_tree_insert(&tree, 0, 0, 0, 100));
    try testing.expect(bz_wp_tree_insert(&tree, 1, 0, 0, 101));
    try testing.expect(bz_wp_tree_insert(&tree, 0, 1, 0, 102));
    try testing.expect(bz_wp_tree_insert(&tree, 5, 5, 5, 103));

    var found: [8]u64 = undefined;
    // Inside chunk 0 only.
    try testing.expectEqual(@as(u32, 1), bz_wp_tree_query_sphere(&tree, .{ .x = 5, .y = 5, .z = 5 }, 1, 10, &found, found.len));
    try testing.expectEqual(@as(u64, 100), found[0]);

    // Crossing x and y faces reaches three chunks.
    try testing.expectEqual(@as(u32, 3), bz_wp_tree_query_sphere(&tree, .{ .x = 9.5, .y = 9.5, .z = 5 }, 1, 10, &found, found.len));

    // Remove one and the region shrinks.
    try testing.expect(bz_wp_tree_remove(&tree, 1, 0, 0));
    try testing.expectEqual(@as(u32, 2), bz_wp_tree_query_sphere(&tree, .{ .x = 9.5, .y = 9.5, .z = 5 }, 1, 10, &found, found.len));

    // A chunk far away is only reached by a matching sphere.
    try testing.expectEqual(@as(u32, 0), bz_wp_tree_query_sphere(&tree, .{ .x = 20, .y = 5, .z = 5 }, 1, 10, &found, found.len));
    try testing.expectEqual(@as(u32, 1), bz_wp_tree_query_sphere(&tree, .{ .x = 55, .y = 55, .z = 55 }, 1, 10, &found, found.len));
    try testing.expectEqual(@as(u64, 103), found[0]);
}

test "C ABI layout" {
    try testing.expectEqual(@as(usize, 12), @sizeOf(BzVec3));
    try testing.expectEqual(@as(usize, 4), @alignOf(BzVec3));
    try testing.expectEqual(@as(usize, 8), @alignOf(BzWpTree));
    try testing.expectEqual(@as(usize, 8), @alignOf(BzWpEntry));
}
