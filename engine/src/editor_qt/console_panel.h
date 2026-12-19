// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <QWidget>

#include <string>
#include <vector>

#include <engine/debug/debug_type.h>

class QPlainTextEdit;

/**
 * @brief Qt version of the ImGui Console menu.
 *
 * Fills the view from Debug::GetDebugHistory() once and then appends the
 * messages received through Debug::GetOnDebugLogEvent(). The event can be
 * triggered from worker threads, so UI work is always posted to the Qt thread.
 * The local history is kept so the Log/Warning/Error filters can be toggled
 * without losing messages.
 */
class ConsolePanel : public QWidget
{
public:
	explicit ConsolePanel(QWidget* parent = nullptr);
	~ConsolePanel() override;

private:
	struct Entry
	{
		std::string message;
		DebugType type = DebugType::Log;
	};

	void AddEntry(const QString& message, DebugType debugType);
	void AppendMessage(const QString& message, DebugType debugType);
	void RebuildOutput();
	[[nodiscard]] bool IsTypeVisible(DebugType debugType) const;
	void OnDebugLog(const std::string& text, DebugType debugType);

	QPlainTextEdit* m_output = nullptr;
	std::vector<Entry> m_entries;
	bool m_showLogs = true;
	bool m_showWarnings = true;
	bool m_showErrors = true;
};
