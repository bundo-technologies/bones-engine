// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
 * @file editor_window.h
 * @brief FLTK shell for the editor.
 *
 * The FLTK build replaces the SDL window and the ImGui docking host. FLTK owns
 * the top-level window, the menu bar and the GL viewport context; the engine
 * keeps rendering cameras into RHI render targets and the viewport blits the
 * editor camera into the default framebuffer.
 */

#if defined(BONES_FLTK)

#include <string>

class EditorWindow
{
public:
	/** @brief Create the FLTK window and make the viewport GL context current. */
	static int Init();

	/** @brief Destroy the FLTK window. Call after the renderer is stopped. */
	static void Stop();

	/** @brief Process pending FLTK events without blocking the engine loop. */
	static void PollEvents();

	/** @brief Make the viewport's GL context current before rendering. */
	static void MakeCurrent();

	/**
	 * @brief Refresh the viewport for the current frame.
	 *
	 * Sizes the editor camera to the viewport and schedules a redraw. Call after
	 * Graphics::Draw() so the camera texture is ready.
	 */
	static void Update();

	/** @brief Flush pending redraws and swap the viewport buffers. */
	static void Flush();

	static void SetTitle(const std::string& title);
	static void SetFullScreen(bool enable);

	/** @brief Switch the fltheme theme by built-in name. */
	static void ApplyTheme(const std::string& name);

	/** @brief Save the opened scene to disk. */
	static void SaveCurrentScene();

	[[nodiscard]] static int GetWidth();
	[[nodiscard]] static int GetHeight();
	[[nodiscard]] static bool IsOpen();
};

#endif
