// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "debug.h"

#include <iostream>

#include <engine/engine_settings.h>
#include <engine/application.h>
#include <engine/network/network.h>
#include <engine/engine.h>
#include <engine/file_system/file_system.h>
#include <engine/file_system/file.h>
#include <engine/time/time.h>
#include <engine/audio/audio_manager.h>
#include <engine/constants.h>
#include "performance.h"

#if !defined(BONES_ZIG_DEBUG)
std::shared_ptr<File> Debug::s_file = nullptr;
#endif
std::string Debug::s_debugText = "";
std::shared_ptr<Socket> Debug::s_socket = nullptr;

float Debug::s_sendProfilerCooldown = 0;
float Debug::s_sendProfilerDelay = 0.2f;
#if !defined(BONES_ZIG_DEBUG)
std::vector<DebugHistory> Debug::s_debugMessageHistory;
#endif

Event<const std::string&, DebugType> Debug::s_onDebugLogEvent;
#if !defined(BONES_ZIG_DEBUG)
size_t Debug::s_lastDebugMessageHistoryIndex = -1;
#endif
MyMutex* debugMutex = nullptr;

#if defined(BONES_ZIG_DEBUG)
namespace
{
	/**
	 * @brief Format a message with the Zig debug core.
	 */
	std::string FormatWithZig(int level, const std::string& text, bool colored)
	{
		const size_t needed = bz_debug_format_length(level, text.size(), colored ? 1 : 0);
		std::string formatted(needed, '\0');
		if (needed == 0)
			return formatted;
		bz_debug_format(level, text.data(), text.size(), colored ? 1 : 0, formatted.data(), formatted.size());
		return formatted;
	}
}
#endif

/**
 * Print an error in the console and the debug file
 */
void Debug::PrintError(const std::string& text, bool hideInEditorConsole)
{
#if defined(BONES_ZIG_DEBUG)
	if (!bz_debug_should_log(BZ_DEBUG_LEVEL_ERROR))
		return;
	const std::string textWithoutColor = FormatWithZig(BZ_DEBUG_LEVEL_ERROR, text, false);
	const std::string textWithColor = FormatWithZig(BZ_DEBUG_LEVEL_ERROR, text, true);
#else
	const std::string finalText = text + '\n';
	const std::string textWithoutColor = "[ERROR] " + finalText;
	const std::string textWithColor = "\033[31m" + textWithoutColor + "\033[37m";
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	PrintInConsole(textWithColor);
#else
	PrintInConsole(textWithoutColor); // Do not print in color on game consoles
#endif
	if (!EngineSettings::values.useDebugger || debugMutex == nullptr || !Engine::IsRunning(false))
	{
		return;
	}

	debugMutex->Lock();
	if(!hideInEditorConsole)
		AddMessageInHistory(text, DebugType::Error);
	PrintInOnlineConsole(text);
	PrintInFile(textWithoutColor);
	if (!hideInEditorConsole)
		s_debugText += textWithoutColor;
	s_onDebugLogEvent.Trigger(text, DebugType::Error);
	debugMutex->Unlock();
}

/**
 * Print a warning in the console and the debug file
 */
void Debug::PrintWarning(const std::string& text, bool hideInEditorConsole)
{
#if defined(BONES_ZIG_DEBUG)
	if (!bz_debug_should_log(BZ_DEBUG_LEVEL_WARNING))
		return;
	const std::string textWithoutColor = FormatWithZig(BZ_DEBUG_LEVEL_WARNING, text, false);
	const std::string textWithColor = FormatWithZig(BZ_DEBUG_LEVEL_WARNING, text, true);
#else
	const std::string finalText = text + '\n';
	const std::string textWithoutColor = "[WARNING] " + finalText;
	const std::string textWithColor = "\033[33m" + textWithoutColor + "\033[37m";
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	PrintInConsole(textWithColor);
#else
	PrintInConsole(textWithoutColor); // Do not print in color on game consoles
#endif
	if (!EngineSettings::values.useDebugger || debugMutex == nullptr || !Engine::IsRunning(false))
	{
		return;
	}

	debugMutex->Lock();
	if (!hideInEditorConsole)
		AddMessageInHistory(text, DebugType::Warning);
	PrintInOnlineConsole(text);
	PrintInFile(textWithoutColor);
	if (!hideInEditorConsole)
		s_debugText += textWithoutColor;
	s_onDebugLogEvent.Trigger(text, DebugType::Warning);
	debugMutex->Unlock();
}

/**
 * @brief Print text in the console and the debug file
 */
void Debug::Print(const std::string& text, bool hideInEditorConsole)
{
#if defined(BONES_ZIG_DEBUG)
	if (!bz_debug_should_log(BZ_DEBUG_LEVEL_LOG))
		return;
	const std::string finalText = FormatWithZig(BZ_DEBUG_LEVEL_LOG, text, false);
	const std::string textWithColor = FormatWithZig(BZ_DEBUG_LEVEL_LOG, text, true);
#else
	const std::string finalText = text + '\n';
	const std::string textWithColor = "\033[37m" + finalText;
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	PrintInConsole(textWithColor);
#else
	PrintInConsole(finalText); // Do not print in color on game consoles
#endif
	if (!EngineSettings::values.useDebugger || debugMutex == nullptr || !Engine::IsRunning(false))
	{
		return;
	}

	debugMutex->Lock();
	if (!hideInEditorConsole)
		AddMessageInHistory(text, DebugType::Log);
	PrintInOnlineConsole(text);

	PrintInFile(finalText);
	if (!hideInEditorConsole)
		s_debugText += finalText; // Disable because cause crashes, why? Maybe thread?
	s_onDebugLogEvent.Trigger(text, DebugType::Log);
	debugMutex->Unlock();
}

void Debug::SendProfilerDataToServer()
{
	if (s_socket)
	{
		if (s_sendProfilerCooldown <= 0)
		{
			s_sendProfilerCooldown = s_sendProfilerDelay;
			if (EngineSettings::values.useProfiler)
			{
				//Add profiler texts
				for (const auto& kv : Performance::s_profilerCategories)
				{
					std::string dat = "--- " + kv.first;
					if (kv.second->profilerList.count(kv.first) != 0)
					{
						dat += ": " + std::to_string(kv.second->profilerList[kv.first]->GetValue()) + ", avg " + std::to_string(kv.second->profilerList[kv.first]->average);
					}
					for (const auto& kv2 : kv.second->profilerList)
					{
						dat += "\n" + kv2.first + " " + std::to_string(kv2.second->average) + " " + std::to_string(kv2.second->GetValue());
					}
					PrintInOnlineConsole(dat);
				}
				PrintInOnlineConsole("");
			}
		}
		else
		{
			s_sendProfilerCooldown -= Time::GetUnscaledDeltaTime();
		}
	}
}

void Debug::PrintInConsole(const std::string& text)
{
#if defined(__PS3__)
	std::cout << text;
#else
	std::cout << text;
#endif
}

void Debug::PrintInFile(const std::string& text)
{
#if defined(BONES_ZIG_DEBUG)
	bz_debug_write_file(text.data(), text.size());
#else
	if (s_file) 
	{
		s_file->Write(text);
	}
#endif
}

void Debug::ClearDebugLogs()
{
	if (debugMutex == nullptr)
		return;

	debugMutex->Lock();
#if defined(BONES_ZIG_DEBUG)
	bz_debug_history_clear();
#else
	s_debugMessageHistory.clear();
	s_lastDebugMessageHistoryIndex = -1;
#endif
	s_debugText.clear();
	debugMutex->Unlock();
}

std::vector<DebugHistory> Debug::GetDebugHistory()
{
#if defined(BONES_ZIG_DEBUG)
	if (debugMutex != nullptr)
		debugMutex->Lock();

	std::vector<DebugHistory> history;
	const size_t historyCount = bz_debug_history_count();
	history.reserve(historyCount);
	for (size_t i = 0; i < historyCount; i++)
	{
		char buffer[BZ_DEBUG_MESSAGE_CAPACITY];
		size_t written = 0;
		int level = 0;
		uint32_t messageCount = 0;
		if (bz_debug_history_get(i, buffer, sizeof(buffer), &written, &level, &messageCount) == 1)
		{
			DebugHistory item;
			item.message.assign(buffer, written);
			item.type = static_cast<DebugType>(level);
			item.count = static_cast<int>(messageCount);
			history.push_back(item);
		}
	}

	if (debugMutex != nullptr)
		debugMutex->Unlock();
	return history;
#else
	if (debugMutex == nullptr)
		return s_debugMessageHistory;

	debugMutex->Lock();
	const std::vector<DebugHistory> history = s_debugMessageHistory;
	debugMutex->Unlock();
	return history;
#endif
}

void Debug::AddMessageInHistory(const std::string& message, DebugType messageType)
{
#if defined(EDITOR)
	if (!Engine::IsRunning(false))
		return;

#if defined(BONES_ZIG_DEBUG)
	bz_debug_history_add(static_cast<int>(messageType), message.data(), message.size());
#else
	const size_t historySize = s_debugMessageHistory.size();
	bool found = false;
	for (size_t i = 0; i < historySize; i++)
	{
		DebugHistory& historyItem = s_debugMessageHistory[i];
		if (historyItem.type == messageType && historyItem.message == message)
		{
			historyItem.count++;
			found = true;
			s_lastDebugMessageHistoryIndex = i;
			break;
		}
	}

	if (!found)
	{
		DebugHistory historyItem;
		historyItem.message = message;
		historyItem.count = 1;
		historyItem.type = messageType;
		s_debugMessageHistory.push_back(historyItem);
		s_lastDebugMessageHistoryIndex = s_debugMessageHistory.size() - 1;
	}
#endif
#endif
}

void Debug::PrintInOnlineConsole(const std::string& text)
{
	if (s_socket)
	{
		const std::string finalText = "{1;" + text + "}";
		s_socket->SendData(finalText);
	}
}

void Debug::ConnectToOnlineConsole()
{
	Print("Connecting to online console...", true);
	s_socket = NetworkManager::CreateSocket("192.168.1.136", 6004);
}

/**
 * @brief Init debug system (call once)
 *
 */
int Debug::Init()
{
#if defined(BONES_ZIG_DEBUG)
	bz_debug_init();
#endif
	if (!EngineSettings::values.useDebugger)
		return 0;

	debugMutex = new MyMutex("DebugMutex");

	std::string fileName = DEBUG_LOG_FILE;
	FileSystem::Delete(fileName);

#if defined(BONES_ZIG_DEBUG)
	if (!bz_debug_open_log_file(fileName.data(), fileName.size()))
	{
		PrintError("-------- Debug file not created --------");
		return -1;
	}
#else
	s_file = FileSystem::MakeFile(fileName);

	if (!s_file->Open(FileMode::WriteCreateFile))
	{
		s_file = nullptr;
		PrintError("-------- Debug file not created --------");
		return -1;
	}
#endif

	Print("-------- Debug initiated --------", true);
	return 0;
}