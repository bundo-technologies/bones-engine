// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine
//
// Zig input core, exposed to the C++ engine through the flat C ABI declared in
// inputs.h. The InputSystem C++ class keeps its public API (and the SDL/Qt
// event feeding) and delegates the state machine here when BONES_ZIG_INPUTS is
// defined (strangler migration).
//
// This file has no dependency on SDL or on any C++ type: the platform layer
// hands over plain values (key codes, pad axes, touch points) and reads back
// plain values.

const std = @import("std");

pub const MAX_CONTROLLER: usize = 8;
pub const INPUT_COUNT: usize = 111;
pub const MAX_TOUCH_SCREENS: usize = 8;
pub const MAX_TOUCHES: usize = 32;

const JOYSTICK_DEAD_ZONE: f32 = 0.25;

// ------------------------------------------------------------------ types

pub const Vec2 = extern struct { x: f32, y: f32 };
pub const Vec2Int = extern struct { x: c_int, y: c_int };

pub const Touch = extern struct {
    position: Vec2Int,
    start_position: Vec2Int,
    finger_id: c_int,
    pressed: c_int,
    held: c_int,
};

const KeyState = struct {
    pressed: bool = false,
    released: bool = false,
    held: bool = false,
};

const Controller = struct {
    keys: [INPUT_COUNT]KeyState = @splat(.{}),
    left_joystick: Vec2 = .{ .x = 0, .y = 0 },
    right_joystick: Vec2 = .{ .x = 0, .y = 0 },
    left_trigger: f32 = 0,
    right_trigger: f32 = 0,
    // Buttons that were held by the gamepad during the previous update, so a
    // button that disappears from the pad is released exactly once.
    pad_held: [INPUT_COUNT]bool = @splat(false),
};

const TouchSlot = struct {
    touch: Touch,
    updated: bool,
};

const TouchScreen = struct {
    count: usize = 0,
    slots: [MAX_TOUCHES]TouchSlot = @splat(.{ .touch = .{
        .position = .{ .x = 0, .y = 0 },
        .start_position = .{ .x = 0, .y = 0 },
        .finger_id = -1,
        .pressed = 0,
        .held = 0,
    }, .updated = false }),
};

// ------------------------------------------------------------------ state

var controllers: [MAX_CONTROLLER]Controller = @splat(.{});

var mouse_position: Vec2 = .{ .x = 0, .y = 0 };
var mouse_speed: Vec2 = .{ .x = 0, .y = 0 };
var mouse_speed_raw: Vec2 = .{ .x = 0, .y = 0 };
var mouse_wheel: f32 = 0;

var touch_screens: [MAX_TOUCH_SCREENS]TouchScreen = @splat(.{});
var touch_screen_count: usize = 0;

// ---------------------------------------------------------------- helpers

fn validController(controller: c_int) ?usize {
    if (controller < 0 or controller >= @as(c_int, @intCast(MAX_CONTROLLER))) return null;
    return @intCast(controller);
}

fn validKey(key: c_int) ?usize {
    if (key < 0 or key >= @as(c_int, @intCast(INPUT_COUNT))) return null;
    return @intCast(key);
}

fn setKey(key: c_int, pressed: bool, controller: c_int) void {
    const controller_index = validController(controller) orelse return;
    const key_index = validKey(key) orelse return;
    const state = &controllers[controller_index].keys[key_index];
    if (pressed) {
        // Same rule as the C++ SetInputPressed: a held key does not fire a
        // second "pressed" pulse.
        if (!state.held) {
            state.pressed = true;
            state.held = true;
        }
    } else {
        // Same rule as SetInputReleased: release is reported even when the key
        // was not held.
        state.released = true;
        state.held = false;
    }
}

fn setKeyInactive(key: c_int, controller: c_int) void {
    const controller_index = validController(controller) orelse return;
    const key_index = validKey(key) orelse return;
    const state = &controllers[controller_index].keys[key_index];
    state.pressed = false;
    state.released = false;
}

// ------------------------------------------------------------------- lifecycle

export fn bz_input_init() void {
    controllers = @splat(.{});
    mouse_position = .{ .x = 0, .y = 0 };
    mouse_speed = .{ .x = 0, .y = 0 };
    mouse_speed_raw = .{ .x = 0, .y = 0 };
    mouse_wheel = 0;
    touch_screens = @splat(.{});
    touch_screen_count = 0;
}

/// Clear the per-frame state: pressed/released pulses and mouse deltas. Held
/// state is kept, like InputSystem::ClearInputs.
export fn bz_input_clear_frame() void {
    for (&controllers) |*controller| {
        for (&controller.keys) |*state| {
            state.pressed = false;
            state.released = false;
        }
    }
    mouse_speed = .{ .x = 0, .y = 0 };
    mouse_speed_raw = .{ .x = 0, .y = 0 };
    mouse_wheel = 0;
}

// ------------------------------------------------------------------- keyboard

export fn bz_input_is_valid_key(key: c_int) c_int {
    return @intFromBool(validKey(key) != null);
}

export fn bz_input_set_key(key: c_int, pressed: c_int, controller: c_int) void {
    setKey(key, pressed != 0, controller);
}

export fn bz_input_set_key_inactive(key: c_int, controller: c_int) void {
    setKeyInactive(key, controller);
}

export fn bz_input_get_key_down(key: c_int, controller: c_int) c_int {
    const controller_index = validController(controller) orelse return 0;
    const key_index = validKey(key) orelse return 0;
    return @intFromBool(controllers[controller_index].keys[key_index].pressed);
}

export fn bz_input_get_key(key: c_int, controller: c_int) c_int {
    const controller_index = validController(controller) orelse return 0;
    const key_index = validKey(key) orelse return 0;
    return @intFromBool(controllers[controller_index].keys[key_index].held);
}

export fn bz_input_get_key_up(key: c_int, controller: c_int) c_int {
    const controller_index = validController(controller) orelse return 0;
    const key_index = validKey(key) orelse return 0;
    return @intFromBool(controllers[controller_index].keys[key_index].released);
}

fn anyKey(controller: c_int, comptime field: []const u8) c_int {
    const controller_index = validController(controller) orelse return 0;
    for (controllers[controller_index].keys) |state| {
        if (@field(state, field)) return 1;
    }
    return 0;
}

export fn bz_input_any_key_down(controller: c_int) c_int {
    return anyKey(controller, "pressed");
}

export fn bz_input_any_key(controller: c_int) c_int {
    return anyKey(controller, "held");
}

export fn bz_input_any_key_up(controller: c_int) c_int {
    return anyKey(controller, "released");
}

// ------------------------------------------------------------------- gamepads

export fn bz_input_get_left_joystick(controller: c_int) Vec2 {
    const controller_index = validController(controller) orelse return .{ .x = 0, .y = 0 };
    return controllers[controller_index].left_joystick;
}

export fn bz_input_get_right_joystick(controller: c_int) Vec2 {
    const controller_index = validController(controller) orelse return .{ .x = 0, .y = 0 };
    return controllers[controller_index].right_joystick;
}

export fn bz_input_get_left_trigger(controller: c_int) f32 {
    const controller_index = validController(controller) orelse return 0;
    return controllers[controller_index].left_trigger;
}

export fn bz_input_get_right_trigger(controller: c_int) f32 {
    const controller_index = validController(controller) orelse return 0;
    return controllers[controller_index].right_trigger;
}

fn inDeadZone(value: f32) bool {
    return value < JOYSTICK_DEAD_ZONE and value > -JOYSTICK_DEAD_ZONE;
}

fn padHeldContains(codes: [*]const c_int, count: usize, key: usize) bool {
    for (codes[0..count]) |code| {
        if (code == @as(c_int, @intCast(key))) return true;
    }
    return false;
}

/// Feed one controller snapshot. `held_button_codes` is the list of KeyCode
/// values currently held by the pad; axes and triggers come straight from the
/// platform layer. Dead zone and pressed/released transitions are computed here.
export fn bz_input_update_controller(
    controller: c_int,
    lx: f32,
    ly: f32,
    rx: f32,
    ry: f32,
    left_trigger: f32,
    right_trigger: f32,
    held_button_codes: ?[*]const c_int,
    held_button_count: usize,
) void {
    const controller_index = validController(controller) orelse return;
    const pad = &controllers[controller_index];

    // Reproduce the C++ dead zone exactly: each axis is zeroed when it is in
    // the dead zone *and* the other axis of the same stick is also in it. The
    // checks are sequential on the already-modified values, like the original.
    var left_x = lx;
    var left_y = ly;
    var right_x = rx;
    var right_y = ry;
    if (inDeadZone(left_x) and @abs(left_y) < JOYSTICK_DEAD_ZONE) left_x = 0;
    if (inDeadZone(left_y) and @abs(left_x) < JOYSTICK_DEAD_ZONE) left_y = 0;
    if (inDeadZone(right_x) and @abs(right_y) < JOYSTICK_DEAD_ZONE) right_x = 0;
    if (inDeadZone(right_y) and @abs(right_x) < JOYSTICK_DEAD_ZONE) right_y = 0;

    pad.left_joystick = .{ .x = left_x, .y = left_y };
    pad.right_joystick = .{ .x = right_x, .y = right_y };
    pad.left_trigger = left_trigger;
    pad.right_trigger = right_trigger;

    // A null list means "no button held", not "leave the buttons alone": the
    // C++ layer always provides a snapshot.
    const count = if (held_button_codes) |_| @min(held_button_count, INPUT_COUNT) else 0;

    // Release the buttons that the pad held last update but not anymore.
    for (0..INPUT_COUNT) |key| {
        if (!pad.pad_held[key]) continue;
        if (held_button_codes) |codes| {
            if (padHeldContains(codes, count, key)) continue;
        }
        if (pad.keys[key].held) setKey(@intCast(key), false, controller);
        pad.pad_held[key] = false;
    }

    // Press the newly held buttons.
    if (held_button_codes) |codes| {
        for (codes[0..count]) |code| {
            const key = validKey(code) orelse continue;
            if (!pad.keys[key].held) setKey(code, true, controller);
            pad.pad_held[key] = true;
        }
    }
}

// --------------------------------------------------------------------- mouse

export fn bz_input_set_mouse_position(x: f32, y: f32) void {
    mouse_position = .{ .x = x, .y = y };
}

export fn bz_input_add_mouse_speed(x: f32, y: f32) void {
    mouse_speed.x += x;
    mouse_speed.y += y;
}

export fn bz_input_add_mouse_speed_raw(x: f32, y: f32) void {
    mouse_speed_raw.x += x;
    mouse_speed_raw.y += y;
}

export fn bz_input_add_mouse_wheel(delta: f32) void {
    mouse_wheel += delta;
}

export fn bz_input_get_mouse_position() Vec2 {
    return mouse_position;
}

export fn bz_input_get_mouse_speed() Vec2 {
    return mouse_speed;
}

export fn bz_input_get_mouse_speed_raw() Vec2 {
    return mouse_speed_raw;
}

export fn bz_input_get_mouse_wheel() f32 {
    return mouse_wheel;
}

// --------------------------------------------------------------------- touch

export fn bz_input_touch_screen_add() c_int {
    if (touch_screen_count >= MAX_TOUCH_SCREENS) return -1;
    touch_screens[touch_screen_count] = .{};
    touch_screen_count += 1;
    return @intCast(touch_screen_count - 1);
}

export fn bz_input_touch_screen_count() c_int {
    return @intCast(touch_screen_count);
}

export fn bz_input_touch_count(screen_index: c_int) c_int {
    if (screen_index < 0 or screen_index >= @as(c_int, @intCast(touch_screen_count))) return 0;
    return @intCast(touch_screens[@intCast(screen_index)].count);
}

export fn bz_input_get_touch(touch_index: c_int, screen_index: c_int, out: ?*Touch) c_int {
    if (screen_index < 0 or screen_index >= @as(c_int, @intCast(touch_screen_count))) return 0;
    const screen = &touch_screens[@intCast(screen_index)];
    if (touch_index < 0 or touch_index >= @as(c_int, @intCast(screen.count))) return 0;
    if (out) |destination| destination.* = screen.slots[@intCast(touch_index)].touch;
    return 1;
}

/// Update or start one touch point, keyed by finger id.
export fn bz_input_touch_update(screen_index: c_int, finger_id: c_int, x: c_int, y: c_int) void {
    if (screen_index < 0 or screen_index >= @as(c_int, @intCast(touch_screen_count))) return;
    const screen = &touch_screens[@intCast(screen_index)];

    for (screen.slots[0..screen.count]) |*slot| {
        if (slot.touch.finger_id != finger_id) continue;
        // Known finger: move it and mark it updated. It is not a new press.
        slot.touch.position = .{ .x = x, .y = y };
        slot.touch.pressed = 0;
        slot.updated = true;
        return;
    }

    if (screen.count >= MAX_TOUCHES) return;
    screen.slots[screen.count] = .{
        .touch = .{
            .position = .{ .x = x, .y = y },
            .start_position = .{ .x = x, .y = y },
            .finger_id = finger_id,
            .pressed = 1,
            .held = 1,
        },
        .updated = true,
    };
    screen.count += 1;
}

/// Remove the touches that were not updated since the previous end of frame,
/// then update the touch-derived mouse position (screen 0, first touch).
export fn bz_input_touch_end_frame() void {
    // The C++ code reads the first touch before removing stale entries.
    if (touch_screen_count != 0 and touch_screens[0].count != 0) {
        const position = touch_screens[0].slots[0].touch.position;
        mouse_position = .{ .x = @floatFromInt(position.x), .y = @floatFromInt(position.y) };
    } else {
        mouse_position = .{ .x = 0, .y = 0 };
    }

    for (touch_screens[0..touch_screen_count]) |*screen| {
        var index: usize = 0;
        while (index < screen.count) {
            if (!screen.slots[index].updated) {
                var move = index;
                while (move + 1 < screen.count) : (move += 1) {
                    screen.slots[move] = screen.slots[move + 1];
                }
                screen.count -= 1;
                continue; // re-check the shifted-in entry at the same index
            }
            screen.slots[index].updated = false;
            index += 1;
        }
    }
}

// --------------------------------------------------------------------- tests

const testing = std.testing;

const KEY_A: c_int = 43;
const KEY_B: c_int = 44;
const KEY_LEFT_CONTROL: c_int = 88;
const MOUSE_LEFT: c_int = 86;
const MOUSE_RIGHT: c_int = 87;
const GAMEPAD_CROSS: c_int = 92;
const GAMEPAD_CIRCLE: c_int = 93;

fn keyHeld(key: c_int, controller: c_int) bool {
    return bz_input_get_key(key, controller) != 0;
}

test "keyboard press, hold and release transitions" {
    bz_input_init();

    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_down(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_up(KEY_A, 0));

    bz_input_set_key(KEY_A, 1, 0);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key_down(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_up(KEY_A, 0));

    // A repeated press does not fire a second pulse.
    bz_input_clear_frame();
    bz_input_set_key(KEY_A, 1, 0);
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_down(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(KEY_A, 0));

    bz_input_set_key(KEY_A, 0, 0);
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key_up(KEY_A, 0));

    // Next frame clears the pulse but keeps the release information only for
    // that frame.
    bz_input_clear_frame();
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_up(KEY_A, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_down(KEY_A, 0));
}

test "any key queries and inactive keys" {
    bz_input_init();
    try testing.expectEqual(@as(c_int, 0), bz_input_any_key_down(0));
    try testing.expectEqual(@as(c_int, 0), bz_input_any_key(0));

    bz_input_set_key(KEY_B, 1, 0);
    try testing.expectEqual(@as(c_int, 1), bz_input_any_key_down(0));
    try testing.expectEqual(@as(c_int, 1), bz_input_any_key(0));
    try testing.expectEqual(@as(c_int, 0), bz_input_any_key_up(0));

    bz_input_set_key_inactive(KEY_B, 0);
    try testing.expectEqual(@as(c_int, 0), bz_input_any_key_down(0));
    // Held is not touched by set_key_inactive.
    try testing.expectEqual(@as(c_int, 1), bz_input_any_key(0));

    bz_input_set_key(KEY_B, 0, 0);
    try testing.expectEqual(@as(c_int, 1), bz_input_any_key_up(0));
}

test "invalid keys and controllers are ignored" {
    bz_input_init();
    try testing.expectEqual(@as(c_int, 0), bz_input_is_valid_key(-1));
    try testing.expectEqual(@as(c_int, 0), bz_input_is_valid_key(INPUT_COUNT));
    try testing.expectEqual(@as(c_int, 1), bz_input_is_valid_key(KEY_A));

    bz_input_set_key(KEY_A, 1, -1);
    bz_input_set_key(KEY_A, 1, MAX_CONTROLLER);
    bz_input_set_key(-1, 1, 0);
    bz_input_set_key(INPUT_COUNT, 1, 0);
    try testing.expectEqual(@as(c_int, 0), bz_input_any_key(0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(KEY_A, -1));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(KEY_A, MAX_CONTROLLER));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(-1, 0));

    // Controllers are independent.
    bz_input_set_key(KEY_A, 1, 1);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(KEY_A, 1));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(KEY_A, 0));
}

test "mouse position, speed and wheel accumulate and clear" {
    bz_input_init();
    bz_input_set_mouse_position(12.5, -3);
    bz_input_add_mouse_speed(2, -1);
    bz_input_add_mouse_speed(1, 4);
    bz_input_add_mouse_speed_raw(3, -2);
    bz_input_add_mouse_wheel(1);
    bz_input_add_mouse_wheel(-0.5);

    const position = bz_input_get_mouse_position();
    try testing.expectEqual(@as(f32, 12.5), position.x);
    try testing.expectEqual(@as(f32, -3), position.y);

    const speed = bz_input_get_mouse_speed();
    try testing.expectEqual(@as(f32, 3), speed.x);
    try testing.expectEqual(@as(f32, 3), speed.y);

    const raw = bz_input_get_mouse_speed_raw();
    try testing.expectEqual(@as(f32, 3), raw.x);
    try testing.expectEqual(@as(f32, -2), raw.y);

    try testing.expectEqual(@as(f32, 0.5), bz_input_get_mouse_wheel());

    bz_input_clear_frame();
    // The position survives, the deltas do not.
    try testing.expectEqual(@as(f32, 12.5), bz_input_get_mouse_position().x);
    try testing.expectEqual(@as(f32, 0), bz_input_get_mouse_speed().x);
    try testing.expectEqual(@as(f32, 0), bz_input_get_mouse_speed_raw().y);
    try testing.expectEqual(@as(f32, 0), bz_input_get_mouse_wheel());
}

test "gamepad dead zone, axes and triggers" {
    bz_input_init();

    // Both axes inside the dead zone: zeroed.
    bz_input_update_controller(0, 0.1, -0.2, 0.24, 0.24, 0.1, 0.2, null, 0);
    var left = bz_input_get_left_joystick(0);
    try testing.expectEqual(@as(f32, 0), left.x);
    try testing.expectEqual(@as(f32, 0), left.y);

    // One axis outside the dead zone keeps both raw values.
    bz_input_update_controller(0, 0.1, 0.9, 0, 0, 0.5, 0.75, null, 0);
    left = bz_input_get_left_joystick(0);
    try testing.expectEqual(@as(f32, 0.1), left.x);
    try testing.expectEqual(@as(f32, 0.9), left.y);
    try testing.expectEqual(@as(f32, 0.5), bz_input_get_left_trigger(0));
    try testing.expectEqual(@as(f32, 0.75), bz_input_get_right_trigger(0));

    // Invalid controller keeps the values untouched and returns zeroes.
    const invalid = bz_input_get_left_joystick(9);
    try testing.expectEqual(@as(f32, 0), invalid.x);
    try testing.expectEqual(@as(f32, 0), invalid.y);
}

test "gamepad buttons press and release" {
    bz_input_init();
    const held = [_]c_int{ GAMEPAD_CROSS, GAMEPAD_CIRCLE };

    bz_input_update_controller(0, 0, 0, 0, 0, 0, 0, &held, held.len);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key_down(GAMEPAD_CROSS, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(GAMEPAD_CIRCLE, 0));

    // Same buttons next frame: no new pulse.
    bz_input_clear_frame();
    bz_input_update_controller(0, 0, 0, 0, 0, 0, 0, &held, held.len);
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key_down(GAMEPAD_CROSS, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(GAMEPAD_CROSS, 0));

    // Circle disappears: it is released, Cross stays held.
    const only_cross = [_]c_int{GAMEPAD_CROSS};
    bz_input_clear_frame();
    bz_input_update_controller(0, 0, 0, 0, 0, 0, 0, &only_cross, only_cross.len);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key_up(GAMEPAD_CIRCLE, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(GAMEPAD_CIRCLE, 0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(GAMEPAD_CROSS, 0));

    // A keyboard-held key is not released by the pad update.
    bz_input_set_key(KEY_LEFT_CONTROL, 1, 0);
    bz_input_update_controller(0, 0, 0, 0, 0, 0, 0, null, 0);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_key(KEY_LEFT_CONTROL, 0));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_key(GAMEPAD_CROSS, 0));
}

test "touch add, move and remove" {
    bz_input_init();
    try testing.expectEqual(@as(c_int, 0), bz_input_touch_screen_count());
    try testing.expectEqual(@as(c_int, 0), bz_input_touch_count(0));

    var touch: Touch = undefined;
    try testing.expectEqual(@as(c_int, 0), bz_input_get_touch(0, 0, &touch));

    try testing.expectEqual(@as(c_int, 0), bz_input_touch_screen_add());
    try testing.expectEqual(@as(c_int, 1), bz_input_touch_screen_count());

    // New finger.
    bz_input_touch_update(0, 7, 10, 20);
    try testing.expectEqual(@as(c_int, 1), bz_input_touch_count(0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_touch(0, 0, &touch));
    try testing.expectEqual(@as(c_int, 10), touch.position.x);
    try testing.expectEqual(@as(c_int, 20), touch.position.y);
    try testing.expectEqual(@as(c_int, 10), touch.start_position.x);
    try testing.expectEqual(@as(c_int, 7), touch.finger_id);
    try testing.expectEqual(@as(c_int, 1), touch.pressed);
    try testing.expectEqual(@as(c_int, 1), touch.held);

    // The same finger moves: not a new press.
    bz_input_touch_update(0, 7, 15, 25);
    try testing.expectEqual(@as(c_int, 1), bz_input_touch_count(0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_touch(0, 0, &touch));
    try testing.expectEqual(@as(c_int, 15), touch.position.x);
    try testing.expectEqual(@as(c_int, 10), touch.start_position.x);
    try testing.expectEqual(@as(c_int, 0), touch.pressed);

    // End of frame keeps the updated finger and moves the mouse there.
    bz_input_touch_end_frame();
    try testing.expectEqual(@as(c_int, 1), bz_input_touch_count(0));
    try testing.expectEqual(@as(f32, 15), bz_input_get_mouse_position().x);

    // No update this frame: the mouse position is read from the last touch
    // before it is removed, then the finger is gone.
    bz_input_touch_end_frame();
    try testing.expectEqual(@as(c_int, 0), bz_input_touch_count(0));
    try testing.expectEqual(@as(f32, 15), bz_input_get_mouse_position().x);
    try testing.expectEqual(@as(f32, 25), bz_input_get_mouse_position().y);

    // With no touch left the position falls back to the origin.
    bz_input_touch_end_frame();
    try testing.expectEqual(@as(f32, 0), bz_input_get_mouse_position().x);
    try testing.expectEqual(@as(f32, 0), bz_input_get_mouse_position().y);

    // Multiple fingers keep their own slots.
    bz_input_touch_update(0, 1, 1, 1);
    bz_input_touch_update(0, 2, 2, 2);
    try testing.expectEqual(@as(c_int, 2), bz_input_touch_count(0));
    try testing.expectEqual(@as(c_int, 1), bz_input_get_touch(0, 0, &touch));
    try testing.expectEqual(@as(c_int, 1), touch.finger_id);
    try testing.expectEqual(@as(c_int, 1), bz_input_get_touch(1, 0, &touch));
    try testing.expectEqual(@as(c_int, 2), touch.finger_id);

    // Out of range touch and screen.
    try testing.expectEqual(@as(c_int, 0), bz_input_get_touch(5, 0, &touch));
    try testing.expectEqual(@as(c_int, 0), bz_input_get_touch(0, 5, &touch));
    try testing.expectEqual(@as(c_int, 0), bz_input_touch_count(5));
}
