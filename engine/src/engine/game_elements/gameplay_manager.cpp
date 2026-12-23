// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "gameplay_manager.h"

#if defined(EDITOR)
#include <editor/editor.h>
#include <editor/ui/menus/basic/game_menu.h>
#include <editor/command/command_manager.h>
#endif

#include <engine/scene_management/scene_manager.h>
#include <engine/game_elements/gameobject.h>
#include <engine/component.h>
#include <engine/tools/scope_benchmark.h>
#include <engine/debug/performance.h>
#include <engine/debug/stack_debug_object.h>
#include <engine/time/time.h>
#include <engine/asset_management/asset_manager.h>
#include <engine/game_elements/component_manager.h>

#if defined(BONES_ZIG_GAMEPLAY)
#define BZ_GP_GET_STATE() (static_cast<GameState>(bz_gp_get_game_state()))
#define BZ_GP_SET_STATE(value) bz_gp_set_game_state(static_cast<BzGameState>(value))
#else
#define BZ_GP_GET_STATE() (s_gameState)
#define BZ_GP_SET_STATE(value) (s_gameState = (value))
#endif

int GameplayManager::gameObjectCount = 0;
bool GameplayManager::componentsListDirty = true;
bool GameplayManager::componentsInitListDirty = true;
std::vector<std::shared_ptr<GameObject>> GameplayManager::gameObjects;
#if defined(EDITOR)
int GameplayManager::gameObjectEditorCount = 0;
std::vector<std::shared_ptr<GameObject>> GameplayManager::gameObjectsEditor;
#endif
std::vector<std::weak_ptr<GameObject>> GameplayManager::gameObjectsToDestroy;
std::vector<std::shared_ptr<Component>> GameplayManager::componentsToDestroy;
std::weak_ptr<Component> GameplayManager::s_lastUpdatedComponent;
Event<> GameplayManager::s_OnPlayEvent;
Event<> GameplayManager::s_OnGameStateChangedEvent;

#if !defined(BONES_ZIG_GAMEPLAY)
GameState GameplayManager::s_gameState = GameState::Stopped;
#endif

std::unordered_map<size_t, std::unique_ptr<BaseComponentList>> ComponentManager::componentLists;

void GameplayManager::Stop()
{
	const GameState previousState = BZ_GP_GET_STATE();

	s_lastUpdatedComponent.reset();
	componentsToDestroy.clear();
	gameObjectsToDestroy.clear();
	gameObjects.clear();
#if defined(EDITOR)
	gameObjectsEditor.clear();
#endif
	gameObjectCount = 0;
#if defined(EDITOR)
	gameObjectEditorCount = 0;
#endif
	componentsListDirty = true;
	componentsInitListDirty = true;
#if defined(BONES_ZIG_GAMEPLAY)
	bz_gp_object_destroy_queue_clear();
	bz_gp_component_destroy_queue_clear();
#endif
	BZ_GP_SET_STATE(GameState::Stopped);
	s_OnPlayEvent.UnbindAll();;

	if (previousState != BZ_GP_GET_STATE())
		s_OnGameStateChangedEvent.Trigger();
}

void GameplayManager::AddGameObject(const std::shared_ptr<GameObject>& gameObject)
{
	XASSERT(gameObject != nullptr, "[GameplayManager::AddGameObject] gameObject is nullptr");

	gameObjects.push_back(gameObject);
	gameObjectCount++;
}

#if defined(EDITOR)
void GameplayManager::AddGameObjectEditor(const std::shared_ptr<GameObject>& gameObject)
{
	XASSERT(gameObject != nullptr, "[GameplayManager::AddGameObjectEditor] gameObject is nullptr");

	gameObjectsEditor.push_back(gameObject);
	gameObjectEditorCount++;
}
#endif

const std::vector<std::shared_ptr<GameObject>>& GameplayManager::GetGameObjects()
{
	return GameplayManager::gameObjects;
}

void GameplayManager::SetGameState(GameState newGameState, bool restoreScene)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	const GameState previousState = BZ_GP_GET_STATE();

#if defined(EDITOR)
	if (newGameState == GameState::Playing && BZ_GP_GET_STATE() == GameState::Stopped) // Start game
	{
		BZ_GP_SET_STATE(GameState::Starting);
		SceneManager::SaveScene(SaveSceneType::SaveSceneForPlayState);
		SceneManager::RestoreScene();
		BZ_GP_SET_STATE(newGameState);
		s_OnPlayEvent.Trigger();
		Time::Reset();
	}
	else if (newGameState == GameState::Stopped && BZ_GP_GET_STATE() != GameState::Stopped) // Stop game
	{
		CommandManager::ClearInGameCommands();
		BZ_GP_SET_STATE(newGameState);
		if (restoreScene)
			SceneManager::RestoreScene();

		AssetManager::ReloadAllMaterials();
	}
	else if ((newGameState == GameState::Paused && BZ_GP_GET_STATE() == GameState::Playing) ||
		(newGameState == GameState::Playing && BZ_GP_GET_STATE() == GameState::Paused)) // Pause / UnPause
	{
		BZ_GP_SET_STATE(newGameState);
	}
	else if ((newGameState == GameState::Paused && BZ_GP_GET_STATE() == GameState::Paused)) // UnPause
	{
		BZ_GP_SET_STATE(GameState::Playing);
	}
	else 
	{
		BZ_GP_SET_STATE(newGameState);
	}

	if (auto menu = Editor::s_lastFocusedGameMenu.lock())
	{
		std::dynamic_pointer_cast<GameMenu>(menu)->needUpdateCamera = true;
	}
#else
	BZ_GP_SET_STATE(newGameState);
#endif

	if (previousState != BZ_GP_GET_STATE())
		s_OnGameStateChangedEvent.Trigger();
}

void GameplayManager::UpdateComponents()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	SCOPED_PROFILER("GameplayManager::UpdateComponents", scopeBenchmark);
	// Order components and initialise new components
	if (componentsListDirty)
	{
		componentsListDirty = false;

		OrderComponents();
		componentsInitListDirty = true;
	}

	if (componentsInitListDirty) 
	{
		if (GetGameState() == GameState::Playing) 
		{
			componentsInitListDirty = false;
			InitialiseComponents();
		}
	}

	if (GetGameState() == GameState::Playing)
	{
		// Update components
		ComponentManager::UpdateComponentLists(s_lastUpdatedComponent);
	}
	s_lastUpdatedComponent.reset();
}

void GameplayManager::OrderComponents()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);
}

void GameplayManager::InitialiseComponents()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	ComponentManager::InitComponentLists();
}

void GameplayManager::RemoveDestroyedGameObjects()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	// Remove destroyed GameObjects from the Engine's GameObjects list
	const size_t gameObjectToDestroyCount = gameObjectsToDestroy.size();
	for (size_t i = 0; i < gameObjectToDestroyCount; i++)
	{
		for (int gIndex = 0; gIndex < gameObjectCount; gIndex++)
		{
			const std::shared_ptr<GameObject>& gameObjectToCheck = gameObjects[gIndex];
			if (gameObjectToCheck == gameObjectsToDestroy[i].lock())
			{
				gameObjects.erase(gameObjects.begin() + gIndex);	
				gameObjectCount--;
				break;
			}
		}
	}
	gameObjectsToDestroy.clear();
}

void GameplayManager::RemoveDestroyedComponents()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	for (auto& component : componentsToDestroy)
	{
		component->RemoveReferences();
		ComponentManager::RemoveComponent(component);
	}
	componentsToDestroy.clear();
}