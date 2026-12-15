// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <functional>
#include <memory>
#include <string>

class QWidget;
class GameObject;
class FileReference;

/**
 * @brief Small helpers shared by the Qt editor panels.
 *
 * The panels talk to the engine through the Editor static API; these helpers
 * keep the selection conversions and the deferred refresh pattern in one
 * place instead of duplicating them in every panel.
 */
namespace QtEditorContext
{
	/** @brief Return the only selected GameObject, or nullptr if the selection is not exactly one object. */
	[[nodiscard]] std::shared_ptr<GameObject> GetSingleSelectedGameObject();

	/** @brief Return the selected file, or nullptr. */
	[[nodiscard]] std::shared_ptr<FileReference> GetSelectedFile();

	/** @brief Check if a GameObject is part of the editor selection. */
	[[nodiscard]] bool IsGameObjectSelected(const std::shared_ptr<GameObject>& gameObject);

	/** @brief Replace (or extend, when additive) the GameObject selection. */
	void SelectGameObject(const std::shared_ptr<GameObject>& gameObject, bool additive);

	/** @brief Clear the GameObject selection (the file selection is left to the caller). */
	void ClearGameObjectSelection();

	/**
	 * @brief Run a callback at the next event-loop turn.
	 *
	 * Engine events can fire in the middle of a Qt signal (or while a widget is
	 * being rebuilt); deferring the work avoids deleting widgets from inside
	 * their own signal handlers.
	 */
	void ScheduleDeferred(QWidget* owner, std::function<void()> callback);

	/** @brief Turn "localPosition" into "Local Position" for the inspector labels. */
	[[nodiscard]] std::string PrettyVariableName(const std::string& variableName);
}
