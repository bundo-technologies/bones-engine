// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <QHash>
#include <QPoint>
#include <QWidget>

#include <memory>

class QTreeWidget;
class QTreeWidgetItem;
class QDropEvent;
class GameObject;

/**
 * @brief Qt version of the ImGui Hierarchy menu.
 *
 * Shows the scene GameObjects as a tree, mirrors the Editor selection and
 * exposes the create/destroy actions through a context menu.
 */
class HierarchyPanel : public QWidget
{
public:
	explicit HierarchyPanel(QWidget* parent = nullptr);
	~HierarchyPanel() override;

private:
	void ScheduleRefresh();
	void Refresh();
	[[nodiscard]] bool IsRenaming() const;
	void SyncSelectionFromEditor();
	void AddGameObject(QTreeWidgetItem* parentItem, const std::shared_ptr<GameObject>& gameObject, int depth);

	void OnTreeSelectionChanged();
	void OnItemDoubleClicked(QTreeWidgetItem* item, int column);
	bool HandleDrop(QDropEvent* event);
	void OnItemChanged(QTreeWidgetItem* item, int column);
	void OnContextMenu(const QPoint& position);

	void OnSelectionChanged();
	void OnHistoryChanged();
	void OnSceneChanged();
	void OnGameStateChanged();

	QTreeWidget* m_tree = nullptr;
	QHash<qulonglong, QTreeWidgetItem*> m_items;
	bool m_refreshing = false;
	bool m_syncingSelection = false;
	bool m_refreshScheduled = false;
};
