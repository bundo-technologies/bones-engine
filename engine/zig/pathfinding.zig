// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

//! Zig pathfinding core for Bones Engine, with the flat C ABI declared in
//! pathfinding.h.
//!
//! Behaviour-preserving port of engine/src/engine/pathfinding/astar.cpp and
//! dijkstras.cpp. Everything is caller-provided memory:
//!
//! * BzAstar owns no allocation: the caller passes the tile array (x_size *
//!   y_size) and the open-list buffer (same capacity).
//! * BzDijkstras works on the caller's dist/path/used_path/nodes arrays and a
//!   caller-provided `explored` scratch array of square_size booleans.
//!
//! Tile references are indices into the tile array (x * y_size + y) or -1 for
//! "none", mirroring the C++ Tile* / nullptr.

const std = @import("std");

// ---------------------------------------------------------------- types

pub const BzAstarTile = extern struct {
    previous: i32,
    g: i32,
    h: i32,
    f: i32,
    x: i32,
    y: i32,
    closed: bool,
    is_obstacle: bool,
    in_list: bool,
};

pub const BzAstar = extern struct {
    grid: [*c]BzAstarTile,
    open: [*c]i32,
    open_count: i32,
    open_capacity: i32,
    x_size: i32,
    y_size: i32,
    start_x: f32,
    start_y: f32,
    end_x: f32,
    end_y: f32,
    current: i32,
    end_tile: i32,
    cant_access: bool,
    low_accuracy: bool,
    can_pass_corners: bool,
};

pub const BzDijkstras = extern struct {
    dist: [*c]i32,
    path: [*c]i32,
    used_path: [*c]i32,
    nodes: [*c][*c]i32,
    square_size: i32,
    path_count: i32,
    explored: [*c]bool,
};

// -------------------------------------------------------------- helpers

const int_max = std.math.maxInt(i32);
const no_tile: i32 = -1;
const dijkstras_infinite: i32 = 99999999;

inline fn validPosition(state: *const BzAstar, x: i32, y: i32) bool {
    return !(x < 0 or y < 0 or x >= state.x_size or y >= state.y_size);
}

inline fn tileFast(state: *const BzAstar, x: i32, y: i32) i32 {
    return x * state.y_size + y;
}

fn tile(state: *const BzAstar, x: i32, y: i32) ?i32 {
    if (state.grid == null or !validPosition(state, x, y)) return null;
    return tileFast(state, x, y);
}

// ---------------------------------------------------------------- A*

pub export fn bz_astar_init(state: *BzAstar, grid: [*c]BzAstarTile, open: [*c]i32, open_capacity: i32, x_size: i32, y_size: i32) void {
    state.grid = grid;
    state.open = open;
    state.open_capacity = open_capacity;
    state.open_count = 0;
    state.x_size = x_size;
    state.y_size = y_size;
    state.current = no_tile;
    state.end_tile = no_tile;
    state.cant_access = false;
    bz_astar_reset(state, true);
}

pub export fn bz_astar_reset(state: *BzAstar, clear_obstacles: bool) void {
    if (state.grid != null and state.x_size > 0 and state.y_size > 0) {
        var x: i32 = 0;
        while (x < state.x_size) : (x += 1) {
            var y: i32 = 0;
            while (y < state.y_size) : (y += 1) {
                const t = &state.grid[@intCast(tileFast(state, x, y))];
                t.g = int_max;
                t.h = 0;
                t.f = 0;
                t.x = x;
                t.y = y;
                t.closed = false;
                t.in_list = false;
                if (clear_obstacles) t.is_obstacle = false;
                t.previous = no_tile;
            }
        }
    }
    state.open_count = 0;
    state.cant_access = false;
}

pub export fn bz_astar_set_obstacle(state: *BzAstar, x: i32, y: i32, is_obstacle: bool) void {
    if (tile(state, x, y)) |index| {
        state.grid[@intCast(index)].is_obstacle = is_obstacle;
    }
}

pub export fn bz_astar_set_destination(state: *BzAstar, start_x: f32, start_y: f32, end_x: f32, end_y: f32) bool {
    if (validPosition(state, @intFromFloat(start_x), @intFromFloat(start_y)) and
        validPosition(state, @intFromFloat(end_x), @intFromFloat(end_y)))
    {
        state.start_x = start_x;
        state.start_y = start_y;
        state.end_x = end_x;
        state.end_y = end_y;
        return true;
    }
    return false;
}

fn getLowestFTile(state: *BzAstar) void {
    const count = state.open_count;
    if (count != 0) {
        var lowest: i32 = state.open[0];
        var index: i32 = 0;
        var i: i32 = 1;
        while (i < count) : (i += 1) {
            const t: i32 = state.open[@intCast(i)];
            if (state.grid[@intCast(lowest)].f > state.grid[@intCast(t)].f) {
                lowest = t;
                index = i;
            } else if (state.grid[@intCast(lowest)].f == state.grid[@intCast(t)].f) {
                if (state.grid[@intCast(lowest)].h > state.grid[@intCast(t)].h) {
                    lowest = t;
                    index = i;
                }
            }
        }

        var j: i32 = index;
        while (j + 1 < count) : (j += 1) {
            state.open[@intCast(j)] = state.open[@intCast(j + 1)];
        }
        state.open_count -= 1;
        state.grid[@intCast(lowest)].closed = true;
        state.current = lowest;
    } else {
        state.cant_access = true;
    }
}

fn processOneStep(state: *BzAstar) void {
    const current = state.current;
    const cx = state.grid[@intCast(current)].x;
    const cy = state.grid[@intCast(current)].y;

    var dx: i32 = -1;
    while (dx < 2) : (dx += 1) {
        var dy: i32 = -1;
        while (dy < 2) : (dy += 1) {
            const maybe_tile = tile(state, dx + cx, dy + cy) orelse continue;
            const t = maybe_tile;
            if (t == current or state.grid[@intCast(t)].closed or state.grid[@intCast(t)].is_obstacle) continue;

            var new_g: i32 = undefined;
            if (@abs(dx) == 1 and @abs(dy) == 1) {
                if (!state.can_pass_corners) {
                    const n1 = tile(state, cx, dy + cy) orelse continue;
                    const n2 = tile(state, dx + cx, cy) orelse continue;
                    if (state.grid[@intCast(n1)].is_obstacle or state.grid[@intCast(n2)].is_obstacle) continue;
                }
                new_g = state.grid[@intCast(current)].g + 14;
            } else {
                new_g = state.grid[@intCast(current)].g + 10;
            }

            if (state.low_accuracy or new_g < state.grid[@intCast(t)].g) {
                state.grid[@intCast(t)].previous = current;
                state.grid[@intCast(t)].g = new_g;

                const ex: i32 = @intFromFloat(state.end_x);
                const ey: i32 = @intFromFloat(state.end_y);
                state.grid[@intCast(t)].h = @as(i32, @intCast(@abs(cx + dx - ex))) * 10 + @as(i32, @intCast(@abs(cy + dy - ey))) * 10;
                state.grid[@intCast(t)].f = state.grid[@intCast(t)].g + state.grid[@intCast(t)].h;

                if (!state.grid[@intCast(t)].in_list) {
                    state.grid[@intCast(t)].in_list = true;
                    if (state.open_count < state.open_capacity) {
                        state.open[@intCast(state.open_count)] = t;
                        state.open_count += 1;
                    }
                }
            }
        }
    }
    getLowestFTile(state);
}

/// Runs A* from the stored start to the stored end and writes the tile indices
/// of the path (start first, end last) into out. Returns the path length. When
/// out is null or out_capacity is too small, the path is still computed and the
/// full length is returned; only the first out_capacity entries are written.
pub export fn bz_astar_get_path(state: *BzAstar, out: ?[*]i32, out_capacity: i32) i32 {
    bz_astar_reset(state, false);

    state.end_tile = tile(state, @intFromFloat(state.end_x), @intFromFloat(state.end_y)) orelse no_tile;
    state.current = tile(state, @intFromFloat(state.start_x), @intFromFloat(state.start_y)) orelse no_tile;
    if (state.end_tile == no_tile or state.current == no_tile) return 0;

    state.grid[@intCast(state.current)].closed = true;
    state.grid[@intCast(state.current)].g = 0;

    if (state.start_x != state.end_x or state.start_y != state.end_y) {
        if (state.grid[@intCast(state.end_tile)].is_obstacle) {
            state.cant_access = true;
        } else {
            while (!state.grid[@intCast(state.end_tile)].closed and !state.cant_access) {
                processOneStep(state);
            }

            if (!state.cant_access) {
                var count: i32 = 0;
                var t: i32 = state.current;
                while (t != no_tile) {
                    if (out) |buffer| {
                        if (count < out_capacity) buffer[@intCast(count)] = t;
                    }
                    count += 1;
                    t = state.grid[@intCast(t)].previous;
                }

                // The walk above is end -> start; reverse the written part.
                if (out) |buffer| {
                    const written: i32 = @min(count, out_capacity);
                    var i: i32 = 0;
                    while (i < @divTrunc(written, 2)) : (i += 1) {
                        const tmp = buffer[@intCast(i)];
                        buffer[@intCast(i)] = buffer[@intCast(written - 1 - i)];
                        buffer[@intCast(written - 1 - i)] = tmp;
                    }
                }
                return count;
            }
        }
    }
    return 0;
}

// -------------------------------------------------------------- Dijkstra

pub export fn bz_dijkstras_get_min(dist: [*c]const i32, visited: [*c]const bool, size: i32) i32 {
    var min_dis: i32 = dijkstras_infinite;
    var vertex_index: i32 = 0;

    var i: i32 = 0;
    while (i < size) : (i += 1) {
        if (!visited[@intCast(i)] and min_dis >= dist[@intCast(i)]) {
            min_dis = dist[@intCast(i)];
            vertex_index = i;
        }
    }
    return vertex_index;
}

pub export fn bz_dijkstras_fill_path(parent: [*c]const i32, path: [*c]i32, i: i32, path_index: i32) void {
    if (parent[@intCast(i)] == -1) return;

    const next_index = path_index + 1;
    bz_dijkstras_fill_path(parent, path, parent[@intCast(i)], next_index);
    path[@intCast(next_index - 1)] = i;
}

fn appendParentPath(parent: [*c]const i32, i: i32, out: ?[*]u8, out_len: usize, written: *usize) void {
    if (parent[@intCast(i)] == -1) return;

    appendParentPath(parent, parent[@intCast(i)], out, out_len, written);

    var buffer: [16]u8 = undefined;
    const text = std.fmt.bufPrint(&buffer, "{d} ", .{i}) catch return;
    for (text) |ch| {
        if (out) |o| {
            if (written.* < out_len) o[written.*] = ch;
        }
        written.* += 1;
    }
}

/// Appends the same path to the parent as std::to_string(i) + " " for each node.
/// Returns the required length; writes at most out_len bytes to out.
pub export fn bz_dijkstras_print_parent_path(parent: [*c]const i32, i: i32, out: ?[*]u8, out_len: usize) usize {
    var written: usize = 0;
    appendParentPath(parent, i, out, out_len, &written);
    return written;
}

pub export fn bz_dijkstras_process(state: *BzDijkstras, source: i32, destination: i32) void {
    const size = state.square_size;
    state.path_count = 0;
    if (source < 0 or source >= size or destination < 0 or destination >= size) return;

    var i: i32 = 0;
    while (i < size) : (i += 1) {
        state.dist[@intCast(i)] = dijkstras_infinite;
        state.path[@intCast(i)] = -1;
        state.explored[@intCast(i)] = false;
    }
    state.dist[@intCast(source)] = 0;

    i = 0;
    while (i < size - 1) : (i += 1) {
        const min_dist_index = bz_dijkstras_get_min(state.dist, state.explored, size);
        state.explored[@intCast(min_dist_index)] = true;

        var j: i32 = 0;
        while (j < size) : (j += 1) {
            if (!state.explored[@intCast(j)] and
                state.dist[@intCast(min_dist_index)] != dijkstras_infinite and
                state.nodes[@intCast(min_dist_index)][@intCast(j)] != 0 and
                state.dist[@intCast(min_dist_index)] + state.nodes[@intCast(min_dist_index)][@intCast(j)] < state.dist[@intCast(j)])
            {
                state.dist[@intCast(j)] = state.dist[@intCast(min_dist_index)] + state.nodes[@intCast(min_dist_index)][@intCast(j)];
                state.path[@intCast(j)] = min_dist_index;
            }
        }
    }

    i = 0;
    while (i < size) : (i += 1) {
        state.used_path[@intCast(i)] = -1;
    }
    bz_dijkstras_fill_path(state.path, state.used_path, destination, 0);

    i = 0;
    while (i < size) : (i += 1) {
        if (state.used_path[@intCast(i)] != -1) {
            state.path_count += 1;
        } else {
            state.used_path[@intCast(i)] = source;
            state.path_count += 1;
            break;
        }
    }

    i = 0;
    while (i < @divTrunc(state.path_count, 2)) : (i += 1) {
        const tmp = state.used_path[@intCast(i)];
        state.used_path[@intCast(i)] = state.used_path[@intCast(state.path_count - 1 - i)];
        state.used_path[@intCast(state.path_count - 1 - i)] = tmp;
    }
}

// --------------------------------------------------------------- tests

const testing = std.testing;

const TestAstar = struct {
    tiles: [100]BzAstarTile = undefined,
    open: [100]i32 = undefined,
    state: BzAstar = undefined,

    fn init(self: *TestAstar, w: i32, h: i32) void {
        self.state = std.mem.zeroes(BzAstar);
        bz_astar_init(&self.state, &self.tiles, &self.open, 100, w, h);
    }
};

fn pathCost(state: *const BzAstar, path: []const i32) i32 {
    var cost: i32 = 0;
    var i: usize = 1;
    while (i < path.len) : (i += 1) {
        const a = state.grid[@intCast(path[i - 1])];
        const b = state.grid[@intCast(path[i])];
        const dx = @abs(a.x - b.x);
        const dy = @abs(a.y - b.y);
        cost += if (dx == 1 and dy == 1) 14 else 10;
    }
    return cost;
}

fn expectValidPath(state: *const BzAstar, path: []const i32) !void {
    try testing.expect(path.len > 0);
    for (path) |index| {
        try testing.expect(!state.grid[@intCast(index)].is_obstacle);
    }
    var i: usize = 1;
    while (i < path.len) : (i += 1) {
        const a = state.grid[@intCast(path[i - 1])];
        const b = state.grid[@intCast(path[i])];
        try testing.expect(@abs(a.x - b.x) <= 1 and @abs(a.y - b.y) <= 1);
        try testing.expect(a.x != b.x or a.y != b.y);
    }
}

test "astar finds the shortest orthogonal path around a wall" {
    var t: TestAstar = .{};
    t.init(10, 10);

    // Vertical wall at x = 4, with a gap at y = 7.
    var y: i32 = 0;
    while (y < 10) : (y += 1) {
        if (y != 7) bz_astar_set_obstacle(&t.state, 4, y, true);
    }
    try testing.expect(bz_astar_set_destination(&t.state, 1, 5, 8, 5));

    var path: [100]i32 = undefined;
    const count = bz_astar_get_path(&t.state, &path, 100);
    try testing.expect(count > 0);
    const p = path[0..@intCast(count)];
    try expectValidPath(&t.state, p);
    try testing.expectEqual(@as(i32, 1), t.state.grid[@intCast(p[0])].x);
    try testing.expectEqual(@as(i32, 5), t.state.grid[@intCast(p[0])].y);
    try testing.expectEqual(@as(i32, 8), t.state.grid[@intCast(p[@intCast(count - 1)])].x);
    try testing.expectEqual(@as(i32, 5), t.state.grid[@intCast(p[@intCast(count - 1)])].y);
    // dx = 7, detour of 2 up and 2 down: two diagonal steps (28) instead of
    // four orthogonal ones (40), so the optimal cost is 70 + 16 = 86.
    try testing.expectEqual(@as(i32, 86), pathCost(&t.state, p));
    try testing.expect(!t.state.cant_access);
}

test "astar returns no path when the destination is walled off" {
    var t: TestAstar = .{};
    t.init(6, 6);
    var y: i32 = 0;
    while (y < 6) : (y += 1) bz_astar_set_obstacle(&t.state, 3, y, true);
    try testing.expect(bz_astar_set_destination(&t.state, 1, 1, 5, 5));

    var path: [36]i32 = undefined;
    const count = bz_astar_get_path(&t.state, &path, 36);
    try testing.expectEqual(@as(i32, 0), count);
    try testing.expect(t.state.cant_access);
}

test "astar obstacle destination is unreachable" {
    var t: TestAstar = .{};
    t.init(5, 5);
    bz_astar_set_obstacle(&t.state, 4, 4, true);
    try testing.expect(bz_astar_set_destination(&t.state, 0, 0, 4, 4));
    var path: [25]i32 = undefined;
    try testing.expectEqual(@as(i32, 0), bz_astar_get_path(&t.state, &path, 25));
}

test "astar diagonal corner rule and diagonal cost" {
    var t: TestAstar = .{};
    t.init(3, 3);
    bz_astar_set_obstacle(&t.state, 0, 1, true);
    bz_astar_set_obstacle(&t.state, 1, 0, true);
    try testing.expect(bz_astar_set_destination(&t.state, 0, 0, 1, 1));

    var path: [9]i32 = undefined;
    try testing.expectEqual(@as(i32, 0), bz_astar_get_path(&t.state, &path, 9));

    t.state.can_pass_corners = true;
    const count = bz_astar_get_path(&t.state, &path, 9);
    try testing.expectEqual(@as(i32, 2), count);
    try testing.expectEqual(@as(i32, 14), pathCost(&t.state, path[0..2]));

    // A free diagonal is allowed and costs 14, an orthogonal step 10.
    var t2: TestAstar = .{};
    t2.init(3, 3);
    try testing.expect(bz_astar_set_destination(&t2.state, 0, 0, 2, 2));
    const c2 = bz_astar_get_path(&t2.state, &path, 9);
    try testing.expectEqual(@as(i32, 3), c2);
    try testing.expectEqual(@as(i32, 28), pathCost(&t2.state, path[0..@intCast(c2)]));
}

test "astar same start and end returns an empty path" {
    var t: TestAstar = .{};
    t.init(4, 4);
    try testing.expect(bz_astar_set_destination(&t.state, 2.5, 2.5, 2.5, 2.5));
    var path: [16]i32 = undefined;
    try testing.expectEqual(@as(i32, 0), bz_astar_get_path(&t.state, &path, 16));
}

test "dijkstra computes the shortest path and cost" {
    var matrix = [4][4]i32{
        .{ 0, 4, 0, 8 },
        .{ 4, 0, 2, 0 },
        .{ 0, 2, 0, 1 },
        .{ 8, 0, 1, 0 },
    };
    var rows: [4][*c]i32 = undefined;
    for (&matrix, 0..) |*row, i| rows[i] = @ptrCast(row);

    var dist: [4]i32 = undefined;
    var path: [4]i32 = undefined;
    var used: [4]i32 = undefined;
    var explored: [4]bool = undefined;

    var state = BzDijkstras{
        .dist = &dist,
        .path = &path,
        .used_path = &used,
        .nodes = &rows,
        .square_size = 4,
        .path_count = 0,
        .explored = &explored,
    };

    bz_dijkstras_process(&state, 0, 3);

    try testing.expectEqual(@as(i32, 7), dist[3]);
    try testing.expectEqual(@as(i32, 4), state.path_count);
    // Reversed parent path: 0 -> 1 -> 2 -> 3.
    try testing.expectEqual(@as(i32, 0), used[0]);
    try testing.expectEqual(@as(i32, 1), used[1]);
    try testing.expectEqual(@as(i32, 2), used[2]);
    try testing.expectEqual(@as(i32, 3), used[3]);
}

test "dijkstra rejects out-of-range endpoints" {
    var matrix = [2][2]i32{ .{ 0, 1 }, .{ 1, 0 } };
    var rows: [2][*c]i32 = undefined;
    for (&matrix, 0..) |*row, i| rows[i] = @ptrCast(row);
    var dist: [2]i32 = undefined;
    var path: [2]i32 = undefined;
    var used: [2]i32 = undefined;
    var explored: [2]bool = undefined;
    var state = BzDijkstras{
        .dist = &dist,
        .path = &path,
        .used_path = &used,
        .nodes = &rows,
        .square_size = 2,
        .path_count = 42,
        .explored = &explored,
    };
    bz_dijkstras_process(&state, 0, 3);
    try testing.expectEqual(@as(i32, 0), state.path_count);
}

test "dijkstra helpers and parent path text" {
    const parent = [_]i32{ -1, 0, 1, 2 };
    var text: [32]u8 = undefined;
    const len = bz_dijkstras_print_parent_path(&parent, 3, &text, text.len);
    try testing.expectEqualStrings("1 2 3 ", text[0..len]);

    // Requesting the length only (no buffer) still reports the full size.
    try testing.expectEqual(len, bz_dijkstras_print_parent_path(&parent, 3, null, 0));

    const dist = [_]i32{ 5, 2, 9 };
    const visited = [_]bool{ false, false, false };
    try testing.expectEqual(@as(i32, 1), bz_dijkstras_get_min(&dist, &visited, 3));

    var path = [_]i32{ 0, 0, 0 };
    bz_dijkstras_fill_path(&parent, &path, 3, 0);
    // fillPath writes from the end: destination 3 fills path[2] first.
    try testing.expectEqual(@as(i32, 3), path[0]);
    try testing.expectEqual(@as(i32, 2), path[1]);
    try testing.expectEqual(@as(i32, 1), path[2]);
}

test "C ABI layout" {
    try testing.expectEqual(@as(usize, 4), @alignOf(BzAstarTile));
    try testing.expectEqual(@as(usize, 8), @alignOf(BzAstar));
    try testing.expectEqual(@as(usize, 8), @alignOf(BzDijkstras));
}
