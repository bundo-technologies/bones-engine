// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if defined(EDITOR)

#include "../unit_test_manager.h"

#include <memory>
#include <string>
#include <vector>

#include <editor/command/command.h>
#include <editor/command/command_manager.h>
#include <editor/editor.h>
#include <engine/debug/debug.h>
#include <engine/engine_settings.h>
#include <engine/file_system/file_reference.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/tools/gameplay_utility.h>

namespace
{
	class TestFileReference : public FileReference
	{
	public:
		ReflectiveData GetReflectiveData() override
		{
			return ReflectiveData();
		}
	};

	class HistoryTestCommand : public Command
	{
	public:
		explicit HistoryTestCommand(int& executeCount) : m_executeCount(executeCount) { }

		void Execute() override { m_executeCount++; }
		void Undo() override { m_undoCount++; }
		void Redo() override { m_redoCount++; }

		int& m_executeCount;
		int m_undoCount = 0;
		int m_redoCount = 0;
	};

	int g_historyChangedCount = 0;

	void CountHistoryChanged()
	{
		g_historyChangedCount++;
	}

	int g_selectionChangedCount = 0;

	void CountSelectionChanged()
	{
		g_selectionChangedCount++;
	}
}

TestResult CommandManagerHistoryTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	CommandManager::ClearCommands();
	g_historyChangedCount = 0;
	Event<>& historyChangedEvent = CommandManager::GetOnHistoryChangedEvent();
	historyChangedEvent.Bind(&CountHistoryChanged);

	EXPECT_FALSE(CommandManager::CanUndo(), "A cleared history can be undone");
	EXPECT_FALSE(CommandManager::CanRedo(), "A cleared history can be redone");

	int executeCount = 0;
	std::shared_ptr<HistoryTestCommand> firstCommand = std::make_shared<HistoryTestCommand>(executeCount);
	CommandManager::AddCommandAndExecute(firstCommand);

	EXPECT_EQUALS(executeCount, 1, "The command has not been executed");
	EXPECT_EQUALS(g_historyChangedCount, 1, "The history changed event did not fire");
	EXPECT_TRUE(CommandManager::CanUndo(), "The command cannot be undone");
	EXPECT_FALSE(CommandManager::CanRedo(), "The command cannot be redone");

	CommandManager::Undo();
	EXPECT_EQUALS(firstCommand->m_undoCount, 1, "The command has not been undone");
	EXPECT_EQUALS(g_historyChangedCount, 2, "The history changed event did not fire on undo");
	EXPECT_FALSE(CommandManager::CanUndo(), "The undone command can still be undone");
	EXPECT_TRUE(CommandManager::CanRedo(), "The undone command cannot be redone");

	CommandManager::Redo();
	EXPECT_EQUALS(firstCommand->m_redoCount, 1, "The command has not been redone");
	EXPECT_EQUALS(g_historyChangedCount, 3, "The history changed event did not fire on redo");
	EXPECT_TRUE(CommandManager::CanUndo(), "The redone command cannot be undone");
	EXPECT_FALSE(CommandManager::CanRedo(), "The redone command can still be redone");

	// Adding a command after an undo drops the redo branch.
	CommandManager::Undo();
	std::shared_ptr<HistoryTestCommand> secondCommand = std::make_shared<HistoryTestCommand>(executeCount);
	CommandManager::AddCommandAndExecute(secondCommand);
	EXPECT_EQUALS(executeCount, 2, "The second command has not been executed");
	EXPECT_TRUE(CommandManager::CanUndo(), "The second command cannot be undone");
	EXPECT_FALSE(CommandManager::CanRedo(), "The redo branch has not been dropped");

	CommandManager::ClearCommands();
	EXPECT_FALSE(CommandManager::CanUndo(), "The cleared history can be undone");
	EXPECT_FALSE(CommandManager::CanRedo(), "The cleared history can be redone");

	historyChangedEvent.Unbind(&CountHistoryChanged);

	END_TEST();
}

TestResult EditorSelectionChangedTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	Editor::ClearSelectedGameObjects();
	g_selectionChangedCount = 0;
	Event<>& selectionChangedEvent = Editor::GetOnSelectionChangedEvent();
	selectionChangedEvent.Bind(&CountSelectionChanged);

	std::shared_ptr<GameObject> gameObject = CreateGameObject("Unit Test Selection");
	EXPECT_NOT_NULL(gameObject, "Failed to create the test GameObject");

	Editor::SetSelectedGameObject(gameObject);
	EXPECT_EQUALS(g_selectionChangedCount, 1, "The selection changed event did not fire");
	EXPECT_TRUE(Editor::IsInSelectedGameObjects(gameObject), "The GameObject is not selected");
	EXPECT_NULL(Editor::GetSelectedFileReference(), "A file reference is selected with the GameObject");

	// Adding an already selected object toggles it off.
	Editor::AddSelectedGameObject(gameObject);
	EXPECT_EQUALS(g_selectionChangedCount, 2, "The selection changed event did not fire on toggle off");
	EXPECT_FALSE(Editor::IsInSelectedGameObjects(gameObject), "The GameObject is still selected");

	Editor::AddSelectedGameObject(gameObject);
	EXPECT_EQUALS(g_selectionChangedCount, 3, "The selection changed event did not fire on toggle on");
	EXPECT_TRUE(Editor::IsInSelectedGameObjects(gameObject), "The GameObject is not selected after toggling");

	Editor::ClearSelectedGameObjects();
	EXPECT_EQUALS(g_selectionChangedCount, 4, "The selection changed event did not fire on clear");
	EXPECT_FALSE(Editor::IsInSelectedGameObjects(gameObject), "The GameObject is still selected after clearing");

	// Clearing an empty selection must not fire the event.
	Editor::ClearSelectedGameObjects();
	EXPECT_EQUALS(g_selectionChangedCount, 4, "The selection changed event fired without a change");

	// A null selection is a no-op once nothing is selected.
	Editor::SetSelectedGameObject(nullptr);
	EXPECT_EQUALS(g_selectionChangedCount, 4, "Selecting null fired the selection changed event");

	// File selection shares the same event and clears the GameObject selection.
	std::shared_ptr<TestFileReference> fileReference = std::make_shared<TestFileReference>();
	Editor::SetSelectedFileReference(fileReference);
	EXPECT_EQUALS(g_selectionChangedCount, 5, "The selection changed event did not fire for the file selection");
	EXPECT_TRUE(Editor::GetSelectedFileReference() == fileReference, "The file reference is not selected");

	Editor::SetSelectedGameObject(gameObject);
	EXPECT_EQUALS(g_selectionChangedCount, 7, "The selection changed event did not fire when switching from a file to a GameObject");
	EXPECT_NULL(Editor::GetSelectedFileReference(), "The file reference is still selected");
	EXPECT_TRUE(Editor::IsInSelectedGameObjects(gameObject), "The GameObject is not selected after switching from a file");

	Editor::ClearSelectedGameObjects();
	EXPECT_EQUALS(g_selectionChangedCount, 8, "The selection changed event did not fire on the final clear");

	selectionChangedEvent.Unbind(&CountSelectionChanged);

	Editor::SetSelectedFileReference(nullptr);
	fileReference.reset();

	Destroy(gameObject);
	GameplayManager::RemoveDestroyedGameObjects();
	gameObject.reset();

	END_TEST();
}

TestResult DebugHistoryTest::Start(std::string& errorOut)
{
	BEGIN_TEST();

	// The history is a copy behind a mutex, so it must always be safe to read.
	const std::vector<DebugHistory> initialHistory = Debug::GetDebugHistory();

	if (EngineSettings::values.useDebugger)
	{
		const std::string marker = "Unit test debug history marker";
		Debug::Print(marker);

		const std::vector<DebugHistory> updatedHistory = Debug::GetDebugHistory();
		EXPECT_TRUE(updatedHistory.size() >= initialHistory.size(), "The debug history shrank");

		int markerCount = -1;
		for (const DebugHistory& item : updatedHistory)
		{
			if (item.message == marker)
			{
				markerCount = item.count;
				break;
			}
		}
		EXPECT_TRUE(markerCount >= 1, "The printed message is missing from the debug history");

		// Reading the history again must not consume or modify the entry.
		int markerCountAfterSecondRead = -1;
		for (const DebugHistory& item : Debug::GetDebugHistory())
		{
			if (item.message == marker)
			{
				markerCountAfterSecondRead = item.count;
				break;
			}
		}
		EXPECT_EQUALS(markerCountAfterSecondRead, markerCount, "Reading the debug history modified the entry");
	}

	END_TEST();
}

#endif
