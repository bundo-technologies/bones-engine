// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <string>
#include <vector>
#include <memory>

#include <engine/api.h>
#include <engine/reflection/reflection.h>
#include <engine/unique_id/unique_id.h>
#include <engine/component.h>
#include <engine/game_elements/component_manager.h>

#if defined(BONES_ZIG_GO)
#include "../../../zig/game_object.h"
#endif

class Transform;

/**
* @brief Create a GameObject with the default name
* @return The created GameObject
*/
[[nodiscard]] API std::shared_ptr<GameObject> CreateGameObject();

/**
* @brief Create a GameObject
* @param name GameObject name
* @return The created GameObject
*/
[[nodiscard]] API std::shared_ptr<GameObject> CreateGameObject(const std::string& name);

#if defined(EDITOR)
/**
* @brief Create a GameObject not visible in the hierarchy [Internal use only]
* @param name GameObject name
* @return The created GameObject
*/
[[nodiscard]] API std::shared_ptr<GameObject> CreateGameObjectEditor(const std::string& name);
#endif

/**
* @brief Find a GameObject with a name
* @param name GameObject name
* @return The found GameObject
*/
[[nodiscard]] API std::shared_ptr<GameObject> FindGameObjectByName(const std::string& name);

/**
* @brief Find GameObjects with a name
* @param name GameObjects name
* @return The found GameObjects
*/
[[nodiscard]] API std::vector<std::shared_ptr<GameObject>> FindGameObjectsByName(const std::string& name);

/**
* @brief Find a GameObject with an id
* @param id GameObject id
* @return The found GameObject
*/
[[nodiscard]] API std::shared_ptr<GameObject> FindGameObjectById(const uint64_t id);

/**
* @brief Find a component with an id
* @param id Component id
* @return The found component
*/
[[nodiscard]] API std::shared_ptr<Component> FindComponentById(const uint64_t id);

class API GameObject : public Reflective, public UniqueId, public std::enable_shared_from_this<GameObject>
{
public:

	GameObject();
	explicit GameObject(const std::string& name);
	GameObject(const GameObject& other) = delete;
	GameObject& operator=(const GameObject&) = delete;

	virtual ~GameObject();

	[[nodiscard]] std::string& GetName()
	{
#if defined(BONES_ZIG_GO)
		// GetName returns a mutable reference, so callers can edit the mirror
		// in place. Flush it to the Zig table before handing it out again.
		SyncNameToZig();
#endif
		return m_name;
	}

	[[nodiscard]] const std::string& GetName() const
	{
		return m_name;
	}

	void SetName(const std::string& name)
	{
		this->m_name = name;
#if defined(BONES_ZIG_GO)
		SyncNameToZig();
#endif
	}

	/**
	* @brief Add a child to the GameObject
	* @param gameObject Child to add
	*/
	void AddChild(const std::shared_ptr<GameObject>& gameObject);

	/**
	* @brief Set GameObject's parent
	* @param gameObject New parent
	*/
	void SetParent(const std::shared_ptr<GameObject>& gameObject);

	/**
	* @brief Add a component
	* @return The added component
	*/
	template <typename T>
	std::enable_if_t<std::is_base_of<Component, T>::value, std::shared_ptr<T>>
	AddComponent()
	{
		std::shared_ptr<T> newComponent = ComponentManager::CreateComponent<T>();
		
		if (!newComponent->m_allowOtherInstanceOnGameObject)
		{
			if (GetComponent<T>() != nullptr)
			{
				RemoveComponent(newComponent);
				return nullptr;
			}
		}

		AddExistingComponent(newComponent);
		return newComponent;
	}

	/**
	* @brief Get a component
	* @return The component
	*/
	template <typename T>
	[[nodiscard]] std::enable_if_t<std::is_base_of<Component, T>::value, std::shared_ptr<T>>
	GetComponent() const
	{
		for (int i = 0; i < m_componentCount; i++)
		{
			if (auto result = std::dynamic_pointer_cast<T>(m_components[i]))
			{
				return result;
			}
		}
		return nullptr;
	}

	/**
	* @brief Get components
	* @return A list of component
	*/
	template <typename T>
	[[nodiscard]] std::enable_if_t<std::is_base_of<Component, T>::value, std::vector<std::shared_ptr<T>>>
	GetComponents() const
	{
		std::vector<std::shared_ptr<T>> componentList;
		for (int i = 0; i < m_componentCount; i++)
		{
			if (auto result = std::dynamic_pointer_cast<T>(m_components[i]))
			{
				componentList.push_back(result);
			}
		}
		return componentList;
	}

	/**
	* @brief Get if the GameObject is marked as active
	*/
	[[nodiscard]] bool IsActive() const
	{
#if defined(BONES_ZIG_GO)
		return bz_go_get_active(m_zigId);
#else
		return m_active;
#endif
	}

	/**
	* @brief Get if the GameObject is active based on his parents active state
	*/
	[[nodiscard]] bool IsLocalActive() const
	{
		return m_localActive;
	}

	/**
	* @brief Set GameObject as active or not
	* @param active Active value
	*/
	void SetActive(const bool active);

	//[[nodiscard]] bool IsStatic() const
	//{
	//	return m_isStatic;
	//}

	/**
	* @brief Get children count
	*/
	[[nodiscard]] uint32_t GetChildrenCount() const
	{
		return static_cast<uint32_t>(m_childCount);
	}

	/**
	* @brief Get component count
	*/
	[[nodiscard]] uint32_t GetComponentCount() const
	{
		return static_cast<uint32_t>(m_componentCount);
	}

	/**
	* @brief Get transform
	*/
	[[nodiscard]] const std::shared_ptr<Transform>& GetTransform() const
	{
		return m_transform;
	}

	/**
	* @brief Get parent GameObject
	*/
	[[nodiscard]] const std::weak_ptr<GameObject>& GetParent() const
	{
		return m_parent;
	}

	/**
	* @brief Get a child by index
	* @param index Child index
	*/
	[[nodiscard]] std::weak_ptr<GameObject> GetChild(int index)
	{
		XASSERT(index >= 0 && index < m_childCount, "Invalid child index");
		return m_children[index];
	}

	[[nodiscard]] std::weak_ptr<GameObject> GetChild(int index) const
	{
		XASSERT(index >= 0 && index < m_childCount, "Invalid child index");
		return m_children[index];
	}

	/**
	* @brief Get a component by index
	* @param index Component index
	*/
	[[nodiscard]] std::shared_ptr<Component> GetComponent(int index) const;

private:
	friend class GameObjectAccessor;
	friend class GameplayManager;
	friend class SceneManager;
	friend class EditorUI;
	friend class InspectorMenu;
	friend class InspectorDeleteGameObjectCommand;
	friend class Transform;
	friend class Canvas;
	friend class Editor;
	friend class PhysicsManager;
	template<typename T>
	friend class ReflectiveChangeValueCommand;
	template<typename T>
	friend class InspectorItemSetActiveCommand;
	friend class Graphics;
	template<typename U, typename T>
	friend class InspectorChangeValueCommand;
	template<typename T>
	friend class InspectorItemSetStaticCommand;
	template <typename T>
	friend bool IsValid(const std::weak_ptr<T>& pointer);

	ReflectiveData GetReflectiveData() override;
	void OnReflectionUpdated() override;

	std::vector<std::shared_ptr<Component>> m_components;
	std::vector<std::weak_ptr<GameObject>> m_children;
	std::string m_name = "GameObject";
	std::weak_ptr<GameObject> m_parent;

#if defined(BONES_ZIG_GO)
	/**
	* @brief Opaque handle in the Zig hierarchy table (engine/zig/game_object.zig)
	*/
	uint32_t m_zigId = 0;

	/**
	* @brief Rebuild the C++ weak_ptr mirrors from the Zig hierarchy table
	*/
	void SyncHierarchyFromZig();

	/**
	* @brief Push the C++ name mirror into the Zig hierarchy table
	*/
	void SyncNameToZig();
#endif

	/**
	* @brief [Internal] Setup the GameObject
	*/
	void Setup();

	/**
	* @brief Remove a component
	* @param component Component to remove
	*/
	void RemoveComponent(const std::shared_ptr <Component>& component);

	/**
	* Get a list of all children
	*/
	[[nodiscard]] std::vector<std::weak_ptr<GameObject>>& GetChildren()
	{
		return m_children;
	}

	/**
	* @brief Add an existing component
	* @param component Component to add
	*/
	void AddExistingComponent(const std::shared_ptr<Component>& component);

	/**
	* @brief Update local active value
	* @param changed The changed GameObject
	*/
	void UpdateActive(const GameObject& changed);

	/**
	* @brief Check if the GameObject is a parent of another GameObject
	*/
	[[nodiscard]] bool IsParentOf(const std::shared_ptr<GameObject>& gameObject);

	std::shared_ptr<Transform> m_transform;

	uint16_t m_childCount = 0;
	uint16_t m_componentCount = 0;

#if defined(EDITOR)
	bool m_isSelected = false;
#endif
	bool m_waitingForDestroy = false;

	bool m_active = true;
	bool m_localActive = true;
	//bool m_isStatic = false;
};
