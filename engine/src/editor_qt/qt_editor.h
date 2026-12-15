// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
 * @file qt_editor.h
 * @brief Qt6 shell for the editor.
 *
 * Qt owns the top-level window and the OpenGL widget context. The engine keeps
 * rendering cameras into RHI render targets; the viewport blits the active
 * camera into the Qt widget's framebuffer.
 */

#if defined(BONES_QT)

#include <string>

class QtEditor
{
public:
	/** @brief Create QApplication, the main window and the GL viewport context. */
	static int Init();

	/** @brief Destroy the Qt window and application. Call after the renderer stops. */
	static void Stop();

	/** @brief Process pending Qt events without blocking the engine loop. */
	static void PollEvents();

	/** @brief Make the viewport's GL context current before rendering. */
	static void MakeCurrent();

	/** @brief Resize the active camera to the viewport and schedule a repaint. */
	static void Update();

	/** @brief Flush the viewport with the current frame. */
	static void Present();

	static void SetTitle(const std::string& title);
	static void SetFullScreen(bool enable);

	/** @brief Save the opened scene to disk. */
	static void SaveCurrentScene();

	[[nodiscard]] static int GetWidth();
	[[nodiscard]] static int GetHeight();
	[[nodiscard]] static bool IsOpen();
};

#endif
