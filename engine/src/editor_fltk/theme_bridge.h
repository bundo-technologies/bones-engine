// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
 * @file theme_bridge.h
 * @brief C boundary to fltheme.
 *
 * fltheme is built against the system libstdc++, while the engine uses Zig's
 * bundled libc++. The theme object owns std::string/std::shared_ptr members,
 * so it must never cross that boundary. This header exposes only opaque
 * pointers and C strings; theme_bridge.cc is compiled with g++ and owns the
 * C++ types.
 */

#if defined(BONES_FLTK)

/** Dock areas, matching fltheme::Fl_Theme_Dock::Area. */
enum BonesDockArea
{
	BONES_DOCK_LEFT_TOP = 0,
	BONES_DOCK_LEFT_BOTTOM = 1,
	BONES_DOCK_RIGHT = 2,
	BONES_DOCK_BOTTOM = 3,
};

extern "C"
{
	/** @brief Install a built-in theme. Returns 1 on success. */
	int bones_fltheme_install(const char* name);

	/** @brief Switch the built-in theme and reapply it to the open window. */
	int bones_fltheme_set(const char* name);

	/** @brief Apply the current theme to an Fl_Widget tree (opaque pointer). */
	void bones_fltheme_apply(void* widget);

	/** @brief Create the dock layout; returns the Fl_Theme_Dock pointer. */
	void* bones_fltheme_dock_create(void* parent, int x, int y, int width, int height);

	/** @brief Add a widget as a tab in one of the dock areas. */
	void bones_fltheme_dock_add_panel(void* dock, int area, void* content, const char* title);

	/** @brief Rectangle reserved for the engine viewport. */
	void bones_fltheme_dock_center(void* dock, int* x, int* y, int* width, int* height);

	/** @brief Resize the dock after the editor window resized. */
	void bones_fltheme_dock_layout(void* dock, int x, int y, int width, int height);

	/** @brief Restore the default dock split ratios. */
	void bones_fltheme_dock_reset(void* dock);

	/** @brief Fill the dock with the M1 placeholder panels. */
	void bones_fltheme_build_shell_panels(void* dock);
}

#endif
