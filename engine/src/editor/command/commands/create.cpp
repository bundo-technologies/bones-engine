// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "create.h"

#include <engine/accessors/acc_gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/debug/debug.h>

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

InspectorAddComponentCommand::InspectorAddComponentCommand(const GameObject& target, const std::string& _componentName) : componentName(_componentName)
{
	m_targetId = target.GetUniqueId();
}

void InspectorAddComponentCommand::Execute()
{
	const std::shared_ptr<GameObject> foundGameObject = FindGameObjectById(m_targetId);
	if (foundGameObject)
	{
		const std::shared_ptr<Component> newComponent = ClassRegistry::AddComponentFromName(componentName, *foundGameObject);
		if (newComponent)
		{
			if (componentId != 0)
			{
				newComponent->SetUniqueId(componentId);
			}
			else 
			{
				componentId = newComponent->GetUniqueId();
			}
			SceneManager::SetIsSceneDirty(true);
		}
		else
		{
			componentId = 0;
		}
	}
}

void InspectorAddComponentCommand::Undo()
{
	std::shared_ptr<GameObject> foundGameObject = FindGameObjectById(m_targetId);
	if (foundGameObject && componentId != 0)
	{
		std::shared_ptr<Component> oldComponent = FindComponentById(componentId);
		if (oldComponent)
		{
			Destroy(oldComponent);
			SceneManager::SetIsSceneDirty(true);
		}
	}
}

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

InspectorCreateGameObjectCommand::InspectorCreateGameObjectCommand(const std::vector<std::weak_ptr<GameObject>>& _targets, CreateGameObjectMode mode)// : targets(_targets)
{
	m_mode = mode;

	for (std::weak_ptr<GameObject> weakTarget : _targets)
	{
		if (auto target = weakTarget.lock())
		{
			m_targets.push_back(target->GetUniqueId());
		}
	}
}

void InspectorCreateGameObjectCommand::Execute()
{
	bool done = false;

	if (m_mode == CreateGameObjectMode::CreateEmpty)
	{
		std::shared_ptr<GameObject> newGameObject = CreateGameObject();
		if (!m_alreadyExecuted)
			createdGameObjects.push_back(newGameObject->GetUniqueId());
		else
			newGameObject->SetUniqueId(createdGameObjects[0]);
		done = true;
	}
	else if (m_mode == CreateGameObjectMode::CreateChild)
	{
		const size_t targetCount = m_targets.size();
		for (size_t i = 0; i < targetCount; i++)
		{
			std::shared_ptr<GameObject> target = FindGameObjectById(m_targets[i]);
			// Keep createdGameObjects aligned with m_targets, 0 means that nothing was created for this target
			if (m_alreadyExecuted && (i >= createdGameObjects.size() || createdGameObjects[i] == 0))
				target = nullptr;
			if (!target && !m_alreadyExecuted)
				createdGameObjects.push_back(0);
			if (target)
			{
				std::shared_ptr<GameObject> newGameObject = CreateGameObject();
				if (!m_alreadyExecuted)
					createdGameObjects.push_back(newGameObject->GetUniqueId());
				else
					newGameObject->SetUniqueId(createdGameObjects[i]);
				std::shared_ptr<Transform> transform = newGameObject->GetTransform();
				newGameObject->SetParent(target);
				transform->SetLocalPosition(Vector3(0));
				transform->SetLocalEulerAngles(Vector3(0));
				transform->SetLocalScale(Vector3(1));
				done = true;
			}
		}
	}
	else if (m_mode == CreateGameObjectMode::CreateParent)
	{
		const size_t targetCount = m_targets.size();
		for (size_t i = 0; i < targetCount; i++)
		{
			std::shared_ptr<GameObject> target = FindGameObjectById(m_targets[i]);
			// Keep createdGameObjects and m_oldParents aligned with m_targets, 0 means that nothing was created for this target
			if (m_alreadyExecuted && (i >= createdGameObjects.size() || createdGameObjects[i] == 0))
				target = nullptr;
			if (!target && !m_alreadyExecuted)
			{
				createdGameObjects.push_back(0);
				m_oldParents.push_back(0);
			}
			if (target)
			{
				std::shared_ptr<GameObject> newGameObject = CreateGameObject();
				if (!m_alreadyExecuted)
					createdGameObjects.push_back(newGameObject->GetUniqueId());
				else
					newGameObject->SetUniqueId(createdGameObjects[i]);
				std::shared_ptr<Transform> transform = newGameObject->GetTransform();
				std::shared_ptr<Transform> selectedTransform = target->GetTransform();
				transform->SetPosition(selectedTransform->GetPosition());
				transform->SetEulerAngles(selectedTransform->GetEulerAngles());
				transform->SetLocalScale(selectedTransform->GetScale());

				if (target->GetParent().lock())
				{
					newGameObject->SetParent(target->GetParent().lock());
				}
				if (!m_alreadyExecuted)
				{
					if (target->GetParent().lock())
						m_oldParents.push_back(target->GetParent().lock()->GetUniqueId());
					else
						m_oldParents.push_back(0);
				}

				target->SetParent(newGameObject);
				done = true;
			}
		}
	}

	m_alreadyExecuted = true;

	if (done)
	{
		Editor::ClearSelectedGameObjects();
		for (uint64_t createdGameObjectId : createdGameObjects)
		{
			std::shared_ptr<GameObject> createdGameObject = FindGameObjectById(createdGameObjectId);
			if (createdGameObject)
				Editor::AddSelectedGameObject(createdGameObject);
		}
		Editor::SetSelectedFileReference(nullptr);
		SceneManager::SetIsSceneDirty(true);
	}
}

void InspectorCreateGameObjectCommand::Undo()
{
	if (createdGameObjects.size() > 0)
	{
		bool done = false;
		if (m_mode != CreateGameObjectMode::CreateParent)
		{
			for (uint64_t gameObjectId : createdGameObjects)
			{
				std::shared_ptr<GameObject> createdGameObject = FindGameObjectById(gameObjectId);
				if (createdGameObject)
					Destroy(createdGameObject);
			}
			done = true;
		}
		else
		{
			const size_t targetCount = m_targets.size();
			for (size_t i = 0; i < targetCount; i++)
			{
				if (i >= m_oldParents.size() || i >= createdGameObjects.size() || createdGameObjects[i] == 0)
					continue;

				std::shared_ptr<GameObject> target = FindGameObjectById(m_targets[i]);
				if (target)
				{
					if (m_oldParents[i] != 0)
					{
						std::shared_ptr<GameObject> oldParent = FindGameObjectById(m_oldParents[i]);
						target->SetParent(oldParent);
					}
					else
						target->SetParent(nullptr);
				}

				std::shared_ptr<GameObject> createdGameObject = FindGameObjectById(createdGameObjects[i]);
				if (createdGameObject)
					Destroy(createdGameObject);
				done = true;
			}
		}

		if (done)
			SceneManager::SetIsSceneDirty(true);
	}
}

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------

InspectorMoveGameObjectCommand::InspectorMoveGameObjectCommand(const std::shared_ptr<GameObject>& movedGameObject, const std::shared_ptr<GameObject>& newParent, int newIndex)
{
	XASSERT(movedGameObject != nullptr, "[InspectorMoveGameObjectCommand] movedGameObject is nullptr");

	m_movedGameObjectId = movedGameObject->GetUniqueId();
	m_newParentId = newParent ? newParent->GetUniqueId() : 0;
	m_newChildIndex = newIndex;

	const std::shared_ptr<GameObject> oldParent = movedGameObject->GetParent().lock();
	m_oldParentId = oldParent ? oldParent->GetUniqueId() : 0;
	m_oldChildIndex = FindGameObjectOrderIndex(movedGameObject, oldParent);
	m_oldAbsoluteIndex = FindGameObjectOrderIndex(movedGameObject, nullptr);

	// Moving into a parent (or inside a parent) does not change the position in
	// the global GameObjects list. Moving to the root uses the requested index.
	m_newAbsoluteIndex = newParent ? m_oldAbsoluteIndex : newIndex;
}

int InspectorMoveGameObjectCommand::FindGameObjectOrderIndex(const std::shared_ptr<GameObject>& gameObject, const std::shared_ptr<GameObject>& parent)
{
	if (!gameObject)
		return -1;

	if (parent)
	{
		GameObjectAccessor accessor(parent);
		std::vector<std::weak_ptr<GameObject>>& children = accessor.GetChildren();
		const size_t childCount = children.size();
		for (size_t i = 0; i < childCount; i++)
		{
			if (children[i].lock() == gameObject)
				return static_cast<int>(i);
		}
	}
	else
	{
		const std::vector<std::shared_ptr<GameObject>>& gameObjects = GameplayManager::gameObjects;
		const size_t gameObjectCount = gameObjects.size();
		for (size_t i = 0; i < gameObjectCount; i++)
		{
			if (gameObjects[i] == gameObject)
				return static_cast<int>(i);
		}
	}
	return -1;
}

bool InspectorMoveGameObjectCommand::Apply(uint64_t parentId, int childIndex, int absoluteIndex)
{
	const std::shared_ptr<GameObject> movedGameObject = FindGameObjectById(m_movedGameObjectId);
	if (!movedGameObject || !IsValid(movedGameObject))
		return false;

	std::shared_ptr<GameObject> parent;
	if (parentId != 0)
	{
		parent = FindGameObjectById(parentId);
		if (!parent || !IsValid(parent))
		{
			Debug::PrintError("[InspectorMoveGameObjectCommand] The target parent no longer exists", true);
			return false;
		}
	}

	if (parent == movedGameObject)
		return false;

	const std::shared_ptr<GameObject> currentParent = movedGameObject->GetParent().lock();
	if (currentParent != parent)
		movedGameObject->SetParent(parent);

	// SetParent refuses invalid moves (for example a parent moved into one of
	// its children), so check that the hierarchy is in the expected state.
	if (movedGameObject->GetParent().lock() != parent)
		return false;

	if (parent)
	{
		GameObjectAccessor accessor(parent);
		std::vector<std::weak_ptr<GameObject>>& children = accessor.GetChildren();

		for (size_t i = 0; i < children.size(); i++)
		{
			if (children[i].lock() == movedGameObject)
			{
				children.erase(children.begin() + i);
				break;
			}
		}

		int insertionIndex = childIndex;
		if (insertionIndex < 0)
			insertionIndex = 0;
		if (insertionIndex > static_cast<int>(children.size()))
			insertionIndex = static_cast<int>(children.size());

		children.insert(children.begin() + insertionIndex, movedGameObject);
		accessor.SetChildrenCount(static_cast<int>(children.size()));
	}

	// Always restore the position in the global list too: a GameObject moved
	// into a parent keeps living in GameplayManager::gameObjects, and its
	// position there must be exact for a later Undo of an older command.
	if (absoluteIndex >= 0)
	{
		std::vector<std::shared_ptr<GameObject>>& gameObjects = GameplayManager::gameObjects;

		for (size_t i = 0; i < gameObjects.size(); i++)
		{
			if (gameObjects[i] == movedGameObject)
			{
				gameObjects.erase(gameObjects.begin() + i);
				break;
			}
		}

		int insertionIndex = absoluteIndex;
		if (insertionIndex < 0)
			insertionIndex = 0;
		if (insertionIndex > static_cast<int>(gameObjects.size()))
			insertionIndex = static_cast<int>(gameObjects.size());

		gameObjects.insert(gameObjects.begin() + insertionIndex, movedGameObject);
		GameplayManager::gameObjectCount = static_cast<int>(gameObjects.size());
	}

	return true;
}

void InspectorMoveGameObjectCommand::Execute()
{
	if (Apply(m_newParentId, m_newChildIndex, m_newAbsoluteIndex))
		SceneManager::SetIsSceneDirty(true);
}

void InspectorMoveGameObjectCommand::Undo()
{
	if (Apply(m_oldParentId, m_oldChildIndex, m_oldAbsoluteIndex))
		SceneManager::SetIsSceneDirty(true);
}
