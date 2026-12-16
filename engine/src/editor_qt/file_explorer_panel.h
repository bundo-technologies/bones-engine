// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <QWidget>

#include <map>
#include <memory>

class QTreeWidget;
class QTreeWidgetItem;
class FileReference;
class ProjectDirectory;

/**
 * @brief Qt version of the ImGui File Explorer menu.
 *
 * Shows the project directory tree (folders and asset files). Selecting a file
 * feeds the Editor file selection, which drives the Inspector, and the tree
 * follows selections made outside the panel (multi-selection, undo, scene
 * changes...).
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

	void OnTreeSelectionChanged();
	void OnItemDoubleClicked(QTreeWidgetItem* item, int column);
	void OnEditorSelectionChanged();
	void OnProjectChanged();

	[[nodiscard]] QTreeWidgetItem* FindFileItem(const std::shared_ptr<FileReference>& fileReference) const;

	QTreeWidget* m_tree = nullptr;
	std::map<QTreeWidgetItem*, std::shared_ptr<FileReference>> m_itemFiles;
	std::map<QTreeWidgetItem*, std::shared_ptr<ProjectDirectory>> m_itemDirectories;
	bool m_refreshing = false;
	bool m_refreshScheduled = false;
	bool m_syncingSelection = false;
};
