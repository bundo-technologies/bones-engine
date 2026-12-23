// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine
//
// C ABI of the Zig input core (engine/zig/inputs.zig).
//
// This header is plain C: no C++ types, no SDL types. The platform layer
// (SDL3 or Qt) feeds plain values in and the engine reads plain values out.
// Key codes are the integer values of the C++ KeyCode enum in
// engine/src/engine/inputs/input_system.h (INPUT_COUNT of them, EMPTY = -1).
//
// The blocking flag (InputSystem::s_blockGameInput) stays in C++: it is
// written directly by the engine loop and checked before these queries.

#ifndef BONES_ZIG_INPUTS_H
#define BONES_ZIG_INPUTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BZ_INPUT_MAX_CONTROLLER 8
#define BZ_INPUT_COUNT 111
#define BZ_INPUT_EMPTY (-1)
#define BZ_INPUT_MAX_TOUCH_SCREENS 8
#define BZ_INPUT_MAX_TOUCHES 32

typedef struct bz_input_vec2
{
	float x;
	float y;
} bz_input_vec2;

typedef struct bz_input_vec2i
{
	int x;
	int y;
} bz_input_vec2i;

typedef struct bz_input_touch
{
	bz_input_vec2i position;
	bz_input_vec2i start_position;
	int finger_id;
	int pressed; /* 0 or 1 */
	int held;    /* 0 or 1 */
} bz_input_touch;

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

/* Reset every controller, the mouse state and the touch screens. */
void bz_input_init(void);

/* Clear the per-frame state: pressed/released pulses and mouse deltas.
 * Held keys and the mouse position are kept (InputSystem::ClearInputs). */
void bz_input_clear_frame(void);

/* ------------------------------------------------------------------ */
/* Keyboard, mouse buttons and gamepad buttons                         */
/* ------------------------------------------------------------------ */

/* 1 if key is a valid KeyCode index (0 .. BZ_INPUT_COUNT-1). */
int bz_input_is_valid_key(int key);

/* Feed a press (pressed != 0) or a release for one controller. */
void bz_input_set_key(int key, int pressed, int controller);

/* Clear the pressed/released pulses of a key without touching its held state. */
void bz_input_set_key_inactive(int key, int controller);

/* 1 if the key was just pressed / is held / was just released. */
int bz_input_get_key_down(int key, int controller);
int bz_input_get_key(int key, int controller);
int bz_input_get_key_up(int key, int controller);

/* 1 if any key of the controller is in the given state. */
int bz_input_any_key_down(int controller);
int bz_input_any_key(int controller);
int bz_input_any_key_up(int controller);

/* ------------------------------------------------------------------ */
/* Gamepads                                                           */
/* ------------------------------------------------------------------ */

bz_input_vec2 bz_input_get_left_joystick(int controller);
bz_input_vec2 bz_input_get_right_joystick(int controller);
float bz_input_get_left_trigger(int controller);
float bz_input_get_right_trigger(int controller);

/* Feed one controller snapshot. held_button_codes is the list of KeyCode
 * values currently held by the pad (may be NULL when none). The dead zone and
 * the pressed/released transitions are computed by the Zig core. */
void bz_input_update_controller(int controller,
								float lx,
								float ly,
								float rx,
								float ry,
								float left_trigger,
								float right_trigger,
								const int* held_button_codes,
								size_t held_button_count);

/* ------------------------------------------------------------------ */
/* Mouse                                                              */
/* ------------------------------------------------------------------ */

void bz_input_set_mouse_position(float x, float y);
void bz_input_add_mouse_speed(float x, float y);
void bz_input_add_mouse_speed_raw(float x, float y);
void bz_input_add_mouse_wheel(float delta);

bz_input_vec2 bz_input_get_mouse_position(void);
bz_input_vec2 bz_input_get_mouse_speed(void);
bz_input_vec2 bz_input_get_mouse_speed_raw(void);
float bz_input_get_mouse_wheel(void);

/* ------------------------------------------------------------------ */
/* Touch                                                              */
/* ------------------------------------------------------------------ */

/* Add a touch screen. Returns its index, or -1 when the maximum is reached. */
int bz_input_touch_screen_add(void);

int bz_input_touch_screen_count(void);

/* Number of active touches of a screen, or 0 for an invalid screen. */
int bz_input_touch_count(int screen_index);

/* Copy one touch into out. Returns 1 on success, 0 for an invalid index. */
int bz_input_get_touch(int touch_index, int screen_index, bz_input_touch* out);

/* Update or start the touch of a finger on a screen. */
void bz_input_touch_update(int screen_index, int finger_id, int x, int y);

/* Remove the touches not updated since the previous call and update the
 * touch-derived mouse position (screen 0, first touch). */
void bz_input_touch_end_frame(void);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_INPUTS_H */
