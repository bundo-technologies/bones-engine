// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <QWidget>

#include <memory>

class QScrollArea;

/**
 * @brief Qt version of the ImGui Inspector menu.
 *
 * Shows the selected GameObject (active flag, name, transform, components and
 * their reflected fields) or the selected file. Reflection fields are built
 * from ReflectiveData and applied through the existing command classes so
 * undo/redo keeps working.
 */
class InspectorPanel : public QWidget
{
public:
	explicit InspectorPanel(QWidget* parent = nullptr);
	~InspectorPanel() override;

private:
	void ScheduleRefresh();
	void Refresh();

	void OnSelectionChanged();
	void OnHistoryChanged();
	void OnSceneChanged();
	void OnGameStateChanged();

	QScrollArea* m_scroll = nullptr;
	QWidget* m_content = nullptr;
	bool m_refreshing = false;
	bool m_refreshScheduled = false;
	// Set just before a command issued by an inspector widget; the history
	// event it triggers must not rebuild the widget that is being edited.
	std::shared_ptr<bool> m_skipHistoryRefresh = std::make_shared<bool>(false);
};
