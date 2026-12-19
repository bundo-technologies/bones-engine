// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
* IMPORTANT: Do not store pointers to GameObjects, Components, Transforms, etc. in commands.
* This is because the pointers can become invalid if the object is deleted. Use the unique id instead.
*/

#include <memory>

#include <editor/editor.h>

#include <editor/command/command.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/transform.h>
#include <engine/class_registry/class_registry.h>
#include <engine/tools/gameplay_utility.h>
#include <engine/scene_management/scene_manager.h>
#include <engine/assertions/assertions.h>

class InspectorAddComponentCommand : public Command
{
public:
	InspectorAddComponentCommand() = delete;
	InspectorAddComponentCommand(const GameObject& target, const std::string& componentName);
	void Execute() override;
	void Undo() override;

	std::string componentName = "";
	uint64_t componentId = 0;
private:
	uint64_t m_targetId = 0;
};

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

ENUM(CreateGameObjectMode, CreateEmpty, CreateChild, CreateParent);

class InspectorCreateGameObjectCommand : public Command
{
public:
	InspectorCreateGameObjectCommand() = delete;
	InspectorCreateGameObjectCommand(const std::vector<std::weak_ptr<GameObject>>& targets, CreateGameObjectMode mode);
	void Execute() override;
	void Undo() override;
	std::vector<uint64_t> createdGameObjects;
private:
	std::vector<uint64_t> m_targets;
	std::vector<uint64_t> m_oldParents;
	CreateGameObjectMode m_mode; // 0 Create Empty, 1 Create Child, 2 Create parent
	bool m_alreadyExecuted = false;
};

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

/**
* @brief Move a GameObject into a parent list at a specific index, with undo/redo
*/
class InspectorMoveGameObjectCommand : public Command
{
public:
	InspectorMoveGameObjectCommand() = delete;
	InspectorMoveGameObjectCommand(const std::shared_ptr<GameObject>& movedGameObject, const std::shared_ptr<GameObject>& newParent, int newIndex);
	void Execute() override;
	void Undo() override;

	/**
	* @brief Get the order index of a GameObject in its parent children list (or in GameplayManager::gameObjects for the root)
	* @return The index, or -1 if not found
	*/
	[[nodiscard]] static int FindGameObjectOrderIndex(const std::shared_ptr<GameObject>& gameObject, const std::shared_ptr<GameObject>& parent);

private:
	[[nodiscard]] bool Apply(uint64_t parentId, int childIndex, int absoluteIndex);

	uint64_t m_movedGameObjectId = 0;
	uint64_t m_newParentId = 0;
	int m_newChildIndex = -1;
	int m_newAbsoluteIndex = -1;
	uint64_t m_oldParentId = 0;
	int m_oldChildIndex = -1;
	int m_oldAbsoluteIndex = -1;
};
