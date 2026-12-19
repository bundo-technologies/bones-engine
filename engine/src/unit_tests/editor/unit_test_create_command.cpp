// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if defined(EDITOR)

#include "../unit_test_manager.h"

#include <engine/debug/debug.h>
#include <engine/game_elements/gameobject.h>
#include <editor/command/commands/create.h>
#include <editor/command/command_manager.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/lighting/lighting.h>
#include <engine/audio/audio_source.h>

TestResult AddComponentCommandTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	std::shared_ptr<GameObject> newGameObject = CreateGameObject();

	EXPECT_EQUALS(newGameObject->GetComponentCount(), 0, "Component is not empty by default");

	//----------------------------------------------------------------------------  Simple test with one component
	{
		InspectorAddComponentCommand addComponentCommand(*newGameObject, "Light");
		addComponentCommand.Execute();
		const uint64_t lightId = addComponentCommand.componentId;

		EXPECT_NOT_NULL(newGameObject->GetComponent<Light>(), "Failed to add Light component");

		EXPECT_TRUE(SceneManager::IsSceneDirty(), "The scene is not dirty");

		addComponentCommand.Undo();

		EXPECT_EQUALS(newGameObject->GetComponentCount(), 0, "Light component has not been removed");

		addComponentCommand.Redo();

		EXPECT_NOT_NULL(newGameObject->GetComponent<Light>(), "Failed to re add Light component");

		EXPECT_EQUALS(newGameObject->GetComponent<Light>()->GetUniqueId(), lightId, "Re added light has wrong unique id");

		addComponentCommand.Undo();

		EXPECT_EQUALS(newGameObject->GetComponentCount(), 0, "Light component has not been removed");
	}

	//----------------------------------------------------------------------------  Advanced test with three components
	{
		InspectorAddComponentCommand addComponentCommandLight(*newGameObject, "Light");
		addComponentCommandLight.Execute();

		EXPECT_NOT_NULL(newGameObject->GetComponent<Light>(), "Failed to add Light component");

		InspectorAddComponentCommand addComponentCommandAudioSource(*newGameObject, "AudioSource");
		addComponentCommandAudioSource.Execute();
		const uint64_t audioSourceId = addComponentCommandAudioSource.componentId;

		EXPECT_NOT_NULL(newGameObject->GetComponent<AudioSource>(), "Failed to add AudioSource component");

		InspectorAddComponentCommand addComponentCommandAudioSource2(*newGameObject, "AudioSource");
		addComponentCommandAudioSource2.Execute();

		EXPECT_EQUALS(newGameObject->GetComponentCount(), 3, "Failed to add AudioSource component");
		EXPECT_NOT_EQUALS(newGameObject->GetComponents<AudioSource>()[0], newGameObject->GetComponents<AudioSource>()[1], "Both AudioSource are the same");

		addComponentCommandAudioSource.Undo();

		EXPECT_EQUALS(newGameObject->GetComponentCount(), 2, "AudioSource component has not been removed");
		EXPECT_NOT_EQUALS(newGameObject->GetComponent<AudioSource>()->GetUniqueId(), audioSourceId, "The wrong AudioSource component has removed");

		addComponentCommandAudioSource2.Undo();
		EXPECT_EQUALS(newGameObject->GetComponentCount(), 1, "AudioSource component has not been removed");

		addComponentCommandLight.Undo();
		EXPECT_EQUALS(newGameObject->GetComponentCount(), 0, "Light component has not been removed");
	}

	Destroy(newGameObject);
	GameplayManager::RemoveDestroyedGameObjects();
	GameplayManager::RemoveDestroyedComponents();
	newGameObject.reset();

	SceneManager::SetIsSceneDirty(false);

	END_TEST();
}

TestResult CreateEmptyGameObjectCommandTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	std::vector<std::weak_ptr<GameObject>> targets;
	InspectorCreateGameObjectCommand command = InspectorCreateGameObjectCommand(targets, CreateGameObjectMode::CreateEmpty);

	EXPECT_EQUALS(command.createdGameObjects.size(), 0, "InspectorCreateGameObjectCommand not correctly initialized");

	command.Execute();

	EXPECT_EQUALS(command.createdGameObjects.size(), 1, "Failed to create a GameObject");

	const uint64_t createdGameObjectId = command.createdGameObjects[0];

	EXPECT_NOT_EQUALS(createdGameObjectId, 0, "Wrong gameobject Id");

	{
		std::shared_ptr<GameObject> gameObject = FindGameObjectById(createdGameObjectId);
		EXPECT_NOT_NULL(gameObject, "Failed to find the GameObject after the creation");
	}
	command.Undo();

	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> gameObject = FindGameObjectById(createdGameObjectId);
		EXPECT_NULL(gameObject, "Failed to undo the command");
	}

	command.Redo();

	{
		std::shared_ptr<GameObject> gameObject = FindGameObjectById(createdGameObjectId);
		EXPECT_NOT_NULL(gameObject, "Failed to find the GameObject after the re-creation");
	}

	command.Undo();

	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> gameObject = FindGameObjectById(createdGameObjectId);
		EXPECT_NULL(gameObject, "Failed to undo the command 2");
	}

	command.Redo();

	{
		std::shared_ptr<GameObject> gameObject = FindGameObjectById(createdGameObjectId);
		EXPECT_NOT_NULL(gameObject, "Failed to find the GameObject after the re-creation 2");
	}

	command.Undo();

	SceneManager::SetIsSceneDirty(false);

	END_TEST();
}

TestResult CreateChildGameObjectCommandTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	std::vector<std::weak_ptr<GameObject>> targets;
	std::shared_ptr<GameObject> parent = CreateGameObject();
	std::shared_ptr<GameObject> parent2 = CreateGameObject();
	targets.push_back(parent);
	targets.push_back(parent2);

	InspectorCreateGameObjectCommand command = InspectorCreateGameObjectCommand(targets, CreateGameObjectMode::CreateChild);

	EXPECT_EQUALS(command.createdGameObjects.size(), 0, "InspectorCreateGameObjectCommand not correctly initialized");

	command.Execute();

	EXPECT_EQUALS(command.createdGameObjects.size(), 2, "Failed to create a GameObject");

	const uint64_t createdGameObjectId0 = command.createdGameObjects[0];
	const uint64_t createdGameObjectId1 = command.createdGameObjects[1];

	EXPECT_NOT_EQUALS(createdGameObjectId0, 0, "Wrong gameobject0 Id");
	EXPECT_NOT_EQUALS(createdGameObjectId1, 0, "Wrong gameobject1 Id");

	{
		std::shared_ptr<GameObject> gameObject0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NOT_NULL(gameObject0, "Failed to find the GameObject after the creation");

		std::shared_ptr<GameObject> gameObject1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NOT_NULL(gameObject1, "Failed to find the GameObject after the creation");

		EXPECT_EQUALS(parent->GetChildrenCount(), 1, "parent has no child");
		EXPECT_EQUALS(parent2->GetChildrenCount(), 1, "parent2 has no child");

		EXPECT_EQUALS(gameObject0->GetParent().lock(), parent, "Wrong parent for gameObject0");
		EXPECT_EQUALS(gameObject1->GetParent().lock(), parent2, "Wrong parent for gameObject1");
	}

	command.Undo();
	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> gameObject0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NULL(gameObject0, "Failed to undo the command");

		std::shared_ptr<GameObject> gameObject1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NULL(gameObject1, "Failed to undo the command");

		EXPECT_EQUALS(parent->GetChildrenCount(), 0, "parent has a child");
		EXPECT_EQUALS(parent2->GetChildrenCount(), 0, "parent2 has a child");
	}

	// Execute again
	command.Redo();

	EXPECT_EQUALS(command.createdGameObjects.size(), 2, "Failed to re-create a GameObject");

	{
		std::shared_ptr<GameObject> gameObject0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NOT_NULL(gameObject0, "Failed to find the GameObject after the re-creation");

		std::shared_ptr<GameObject> gameObject1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NOT_NULL(gameObject1, "Failed to find the GameObject after the re-creation");

		EXPECT_EQUALS(parent->GetChildrenCount(), 1, "parent has no child");
		EXPECT_EQUALS(parent2->GetChildrenCount(), 1, "parent2 has no child");

		EXPECT_EQUALS(gameObject0->GetParent().lock(), parent, "Wrong parent for gameObject0");
		EXPECT_EQUALS(gameObject1->GetParent().lock(), parent2, "Wrong parent for gameObject1");
	}

	command.Undo();
	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> gameObject0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NULL(gameObject0, "Failed to undo the command");

		std::shared_ptr<GameObject> gameObject1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NULL(gameObject1, "Failed to undo the command");

		EXPECT_EQUALS(parent->GetChildrenCount(), 0, "parent has a child");
		EXPECT_EQUALS(parent2->GetChildrenCount(), 0, "parent2 has a child");
	}

	Destroy(parent);
	Destroy(parent2);
	GameplayManager::RemoveDestroyedGameObjects();
	SceneManager::SetIsSceneDirty(false);

	END_TEST();
}

TestResult CreateParentGameObjectCommandTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	std::vector<std::weak_ptr<GameObject>> targets;
	std::shared_ptr<GameObject> gameObject0 = CreateGameObject();
	std::shared_ptr<GameObject> gameObject1 = CreateGameObject();
	targets.push_back(gameObject0);
	targets.push_back(gameObject1);

	InspectorCreateGameObjectCommand command = InspectorCreateGameObjectCommand(targets, CreateGameObjectMode::CreateParent);

	EXPECT_EQUALS(command.createdGameObjects.size(), 0, "InspectorCreateGameObjectCommand not correctly initialized");

	command.Execute();

	EXPECT_EQUALS(command.createdGameObjects.size(), 2, "Failed to create a GameObject");

	const uint64_t createdGameObjectId0 = command.createdGameObjects[0];
	const uint64_t createdGameObjectId1 = command.createdGameObjects[1];

	EXPECT_NOT_EQUALS(createdGameObjectId0, 0, "Wrong gameobject0 Id");
	EXPECT_NOT_EQUALS(createdGameObjectId1, 0, "Wrong gameobject1 Id");

	{
		std::shared_ptr<GameObject> parent0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NOT_NULL(gameObject0, "Failed to find the GameObject after the creation");

		std::shared_ptr<GameObject> parent1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NOT_NULL(gameObject1, "Failed to find the GameObject after the creation");

		EXPECT_EQUALS(parent0->GetChildrenCount(), 1, "gameObject0 has no child");
		EXPECT_EQUALS(parent1->GetChildrenCount(), 1, "gameObject1 has no child");

		EXPECT_EQUALS(gameObject0->GetParent().lock(), parent0, "Wrong parent for gameObject0");
		EXPECT_EQUALS(gameObject1->GetParent().lock(), parent1, "Wrong parent for gameObject1");
	}

	command.Undo();
	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> parent0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NULL(parent0, "Failed to undo the command");

		std::shared_ptr<GameObject> parent1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NULL(parent1, "Failed to undo the command");

		EXPECT_NULL(gameObject0->GetParent().lock(), "Wrong parent for gameObject0");
		EXPECT_NULL(gameObject1->GetParent().lock(), "Wrong parent for gameObject1");
	}

	// Execute again
	command.Redo();

	{
		std::shared_ptr<GameObject> parent0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NOT_NULL(gameObject0, "Failed to find the GameObject after the creation");

		std::shared_ptr<GameObject> parent1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NOT_NULL(gameObject1, "Failed to find the GameObject after the creation");

		EXPECT_EQUALS(parent0->GetChildrenCount(), 1, "gameObject0 has no child");
		EXPECT_EQUALS(parent1->GetChildrenCount(), 1, "gameObject1 has no child");

		EXPECT_EQUALS(gameObject0->GetParent().lock(), parent0, "Wrong parent for gameObject0");
		EXPECT_EQUALS(gameObject1->GetParent().lock(), parent1, "Wrong parent for gameObject1");
	}

	command.Undo();
	GameplayManager::RemoveDestroyedGameObjects();

	{
		std::shared_ptr<GameObject> parent0 = FindGameObjectById(createdGameObjectId0);
		EXPECT_NULL(parent0, "Failed to undo the command");

		std::shared_ptr<GameObject> parent1 = FindGameObjectById(createdGameObjectId1);
		EXPECT_NULL(parent1, "Failed to undo the command");

		EXPECT_NULL(gameObject0->GetParent().lock(), "Wrong parent for gameObject0");
		EXPECT_NULL(gameObject1->GetParent().lock(), "Wrong parent for gameObject1");
	}

	Destroy(gameObject0);
	Destroy(gameObject1);
	GameplayManager::RemoveDestroyedGameObjects();
	SceneManager::SetIsSceneDirty(false);

	END_TEST();
}

TestResult MoveGameObjectCommandTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	CommandManager::ClearCommands();
	SceneManager::SetIsSceneDirty(false);

	const auto rootIndex = [](const std::shared_ptr<GameObject>& gameObject)
	{
		return InspectorMoveGameObjectCommand::FindGameObjectOrderIndex(gameObject, nullptr);
	};
	const auto childIndex = [](const std::shared_ptr<GameObject>& parent, const std::shared_ptr<GameObject>& child)
	{
		return InspectorMoveGameObjectCommand::FindGameObjectOrderIndex(child, parent);
	};

	//----------------------------------------------------------------- Same parent ordering
	const std::shared_ptr<GameObject> a = CreateGameObject("MoveTest_A");
	const std::shared_ptr<GameObject> b = CreateGameObject("MoveTest_B");
	const std::shared_ptr<GameObject> c = CreateGameObject("MoveTest_C");
	EXPECT_NOT_NULL(a, "Failed to create A");
	EXPECT_NOT_NULL(b, "Failed to create B");
	EXPECT_NOT_NULL(c, "Failed to create C");

	const int initialA = rootIndex(a);
	const int initialB = rootIndex(b);
	const int initialC = rootIndex(c);
	EXPECT_TRUE(initialA >= 0 && initialA < initialB && initialB < initialC, "Unexpected initial root order");

	EXPECT_TRUE(Editor::MoveGameObject(c, a, GameObjectMoveMode::Before), "Failed to move C before A");
	EXPECT_TRUE(rootIndex(c) < rootIndex(a), "C is not before A");
	EXPECT_TRUE(rootIndex(a) < rootIndex(b), "A is not before B");

	CommandManager::Undo();
	EXPECT_EQUALS(rootIndex(a), initialA, "A was not restored by undo");
	EXPECT_EQUALS(rootIndex(b), initialB, "B was not restored by undo");
	EXPECT_EQUALS(rootIndex(c), initialC, "C was not restored by undo");

	CommandManager::Redo();
	EXPECT_TRUE(rootIndex(c) < rootIndex(a), "C is not before A after redo");
	CommandManager::Undo();

	//----------------------------------------------------------------- Root -> child
	EXPECT_TRUE(Editor::MoveGameObject(c, a, GameObjectMoveMode::Reparent), "Failed to move C into A");
	EXPECT_EQUALS(c->GetParent().lock(), a, "C has the wrong parent");
	EXPECT_EQUALS(childIndex(a, c), 0, "C is not the first child of A");

	const std::shared_ptr<GameObject> d = CreateGameObject("MoveTest_D");
	EXPECT_NOT_NULL(d, "Failed to create D");
	EXPECT_TRUE(Editor::MoveGameObject(d, a, GameObjectMoveMode::Reparent), "Failed to move D into A");
	EXPECT_EQUALS(childIndex(a, c), 0, "C is not the first child of A");
	EXPECT_EQUALS(childIndex(a, d), 1, "D is not the second child of A");

	//----------------------------------------------------------------- Same parent child ordering
	EXPECT_TRUE(Editor::MoveGameObject(c, d, GameObjectMoveMode::After), "Failed to move C after D");
	EXPECT_TRUE(childIndex(a, d) < childIndex(a, c), "C is not after D");

	CommandManager::Undo();
	EXPECT_TRUE(childIndex(a, c) < childIndex(a, d), "The child order was not restored by undo");

	//----------------------------------------------------------------- Child -> root
	EXPECT_TRUE(Editor::MoveGameObject(c, b, GameObjectMoveMode::Before), "Failed to move C before B in the root list");
	EXPECT_NULL(c->GetParent().lock(), "C is still a child");
	EXPECT_TRUE(rootIndex(c) < rootIndex(b), "C is not before B in the root list");

	CommandManager::Undo();
	EXPECT_EQUALS(c->GetParent().lock(), a, "C did not return into A");
	EXPECT_TRUE(childIndex(a, c) < childIndex(a, d), "C is not back before D");

	CommandManager::ClearCommands();
	Destroy(a);
	Destroy(b);
	GameplayManager::RemoveDestroyedGameObjects();
	GameplayManager::RemoveDestroyedComponents();

	//----------------------------------------------------------------- Undo absolute order regression
	// A child moved to the root must restore its absolute position in
	// GameplayManager::gameObjects, otherwise undoing an older root move
	// restores the wrong root order.
	const std::shared_ptr<GameObject> x = CreateGameObject("MoveTest_X");
	const std::shared_ptr<GameObject> p = CreateGameObject("MoveTest_P");
	const std::shared_ptr<GameObject> q = CreateGameObject("MoveTest_Q");
	EXPECT_NOT_NULL(x, "Failed to create X");
	EXPECT_NOT_NULL(p, "Failed to create P");
	EXPECT_NOT_NULL(q, "Failed to create Q");

	EXPECT_TRUE(Editor::MoveGameObject(x, p, GameObjectMoveMode::Reparent), "Failed to move X into P");
	EXPECT_TRUE(Editor::MoveGameObject(p, q, GameObjectMoveMode::After), "Failed to move P after Q");
	EXPECT_TRUE(rootIndex(q) < rootIndex(p), "P is not after Q");
	EXPECT_TRUE(Editor::MoveGameObject(x, nullptr, -1), "Failed to move X to the root");
	EXPECT_NULL(x->GetParent().lock(), "X is still a child");

	CommandManager::Undo(); // X back into P
	EXPECT_EQUALS(x->GetParent().lock(), p, "X did not return into P");

	CommandManager::Undo(); // P back before Q
	EXPECT_TRUE(rootIndex(p) < rootIndex(q), "P is not back before Q after undo");

	CommandManager::Redo(); // P after Q
	CommandManager::Redo(); // X to the root
	EXPECT_TRUE(rootIndex(q) < rootIndex(p), "P is not after Q after redo");
	EXPECT_NULL(x->GetParent().lock(), "X is not a root after redo");

	CommandManager::ClearCommands();
	Destroy(x);
	Destroy(p);
	Destroy(q);
	GameplayManager::RemoveDestroyedGameObjects();
	GameplayManager::RemoveDestroyedComponents();
	SceneManager::SetIsSceneDirty(false);

	END_TEST();
}

#endif
