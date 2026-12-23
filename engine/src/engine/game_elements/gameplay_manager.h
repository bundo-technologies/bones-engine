// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
 * [Internal]
 */

#include <vector>
#include <memory>
#include <engine/event_system/event_system.h>
#include <bitset>

#if defined(BONES_ZIG_GAMEPLAY)
#include "../../../zig/gameplay.h"
#endif

class GameObject;
class Component;

// Values must match BzGameState in engine/zig/gameplay.h.
enum class GameState
{
	Stopped = 0,
	Paused = 1,
	Starting = 2,
	Playing = 3
};

class GameplayManager
{
public:
	static void Stop();

	/**
	* @brief Add a component into the game
	* @param gameObject GameObject to add
	*/
	static void AddGameObject(const std::shared_ptr<GameObject>& gameObject);

#if defined(EDITOR)
	/**
	* @brief Add a component into the engine only (Not visible from the game)
	* @param gameObject GameObject to add
	*/
	static void AddGameObjectEditor(const std::shared_ptr<GameObject>& gameObject);
#endif

	/**
	* @brief Get all GameObjects
	*/
	static const std::vector<std::shared_ptr<GameObject>>& GetGameObjects();

	static bool componentsListDirty;
	static bool componentsInitListDirty;
	static int gameObjectCount;
	static std::vector<std::shared_ptr<GameObject>> gameObjects;
#if defined(EDITOR)
	static int gameObjectEditorCount;
	static std::vector<std::shared_ptr<GameObject>> gameObjectsEditor;
#endif
	static std::vector<std::weak_ptr<GameObject>> gameObjectsToDestroy;
	static std::vector<std::shared_ptr<Component>> componentsToDestroy;

	/**
	* @brief Update all active components
	*/
	static void UpdateComponents();

	/**
	* @brief Order components by their update order
	*/
	static void OrderComponents();

	/**
	* @brief Initialise all components
	*/
	static void InitialiseComponents();

	/**
	* @brief Remove destroyed GameObjects
	*/
	static void RemoveDestroyedGameObjects();

	/**
	* @brief Remove destroyed components
	*/
	static void RemoveDestroyedComponents();

	/**
	* @brief Set game state
	* @param _gameState New game state
	* @param restoreScene If true, the scene will be restored
	*/
	static void SetGameState(GameState _gameState, bool restoreScene);

	/**
	* @brief Get game state
	*/
	[[nodiscard]] static inline GameState GetGameState()
	{
#if defined(BONES_ZIG_GAMEPLAY)
		return static_cast<GameState>(bz_gp_get_game_state());
#else
		return s_gameState;
#endif
	}

	/**
	* @brief Get the OnPlay event
	*/
	[[nodiscard]] static inline Event<>& GetOnPlayEvent()
	{
		return s_OnPlayEvent;
	}

	/**
	* @brief Get the event called when the game state changes
	*/
	[[nodiscard]] static inline Event<>& GetOnGameStateChangedEvent()
	{
		return s_OnGameStateChangedEvent;
	}

	/**
	* Get a weak pointer to the last updated component (only for debug)
	*/
	[[nodiscard]] static const std::weak_ptr<Component>& GetLastUpdatedComponent()
	{
		return s_lastUpdatedComponent;
	}

private:
	static std::weak_ptr<Component> s_lastUpdatedComponent;

	static Event<> s_OnPlayEvent;
	static Event<> s_OnGameStateChangedEvent;

#if !defined(BONES_ZIG_GAMEPLAY)
	static GameState s_gameState;
#endif
};

