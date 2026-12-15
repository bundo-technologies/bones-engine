// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <QWidget>

#include <memory>

class QTreeWidget;
class QTreeWidgetItem;
class ProjectDirectory;

/**
 * @brief Qt version of the ImGui File Explorer menu.
 *
 * Shows the project directory tree (folders and asset files). Clicking a file
 * feeds the Editor file selection, which drives the Inspector.
 */
class FileExplorerPanel : public QWidget
{
public:
	explicit FileExplorerPanel(QWidget* parent = nullptr);
	~FileExplorerPanel() override;

private:
	void ScheduleRefresh();
	void Refresh();
	void AddDirectory(QTreeWidgetItem* parentItem, const std::shared_ptr<ProjectDirectory>& directory, int depth);

	void OnItemClicked(QTreeWidgetItem* item, int column);
	void OnItemDoubleClicked(QTreeWidgetItem* item, int column);

	void OnProjectChanged();

	QTreeWidget* m_tree = nullptr;
	bool m_refreshing = false;
	bool m_refreshScheduled = false;
};
