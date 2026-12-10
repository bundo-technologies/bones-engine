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

extern "C"
{
	/** @brief Install a built-in theme. Returns 1 on success. */
	int bones_fltheme_install(const char* name);

	/** @brief Switch the built-in theme and reapply it to the open window. */
	int bones_fltheme_set(const char* name);

	/** @brief Apply the current theme to an Fl_Widget tree (opaque pointer). */
	void bones_fltheme_apply(void* widget);

	/** @brief Build the demo side panel; returns the Fl_Group pointer. */
	void* bones_fltheme_build_panel(void* parent, int x, int y, int width, int height);

	/** @brief Relayout the demo side panel after the window resized. */
	void bones_fltheme_layout_panel(void* panel, int x, int y, int width, int height);
}

#endif
