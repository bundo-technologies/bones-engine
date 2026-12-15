// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "hierarchy_panel.h"

#include "qt_editor_context.h"

#include <QAction>
#include <QItemSelectionModel>
#include <QMenu>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QVariant>

#include <vector>

#include <editor/command/command_manager.h>
#include <editor/command/commands/delete.h>
#include <editor/editor.h>
#include <engine/event_system/event_system.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/scene_management/scene_manager.h>

HierarchyPanel::HierarchyPanel(QWidget* parent) : QWidget(parent)
{
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_tree = new QTreeWidget(this);
	m_tree->setHeaderHidden(true);
	m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	m_tree->setUniformRowHeights(true);
	m_tree->setExpandsOnDoubleClick(true);
	layout->addWidget(m_tree);

	QObject::connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() { OnTreeSelectionChanged(); });
	QObject::connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& position) { OnContextMenu(position); });

	Editor::GetOnSelectionChangedEvent().Bind(&HierarchyPanel::OnSelectionChanged, this);
	CommandManager::GetOnHistoryChangedEvent().Bind(&HierarchyPanel::OnHistoryChanged, this);
	SceneManager::GetOnSceneChangedEvent().Bind(&HierarchyPanel::OnSceneChanged, this);
	GameplayManager::GetOnGameStateChangedEvent().Bind(&HierarchyPanel::OnGameStateChanged, this);

	ScheduleRefresh();
}

HierarchyPanel::~HierarchyPanel()
{
	Editor::GetOnSelectionChangedEvent().Unbind(&HierarchyPanel::OnSelectionChanged, this);
	CommandManager::GetOnHistoryChangedEvent().Unbind(&HierarchyPanel::OnHistoryChanged, this);
	SceneManager::GetOnSceneChangedEvent().Unbind(&HierarchyPanel::OnSceneChanged, this);
	GameplayManager::GetOnGameStateChangedEvent().Unbind(&HierarchyPanel::OnGameStateChanged, this);
}

void HierarchyPanel::ScheduleRefresh()
{
	if (m_refreshScheduled)
	{
		return;
	}

	m_refreshScheduled = true;
	QTimer::singleShot(0, this, [this]()
		{
			m_refreshScheduled = false;
			Refresh();
		});
}

void HierarchyPanel::Refresh()
{
	if (m_refreshing)
	{
		return;
	}
	QScopedValueRollback<bool> refreshingGuard(m_refreshing, true);

	// Keep the user's expansion state across rebuilds.
	QSet<qulonglong> expandedIds;
	for (auto it = m_items.cbegin(); it != m_items.cend(); ++it)
	{
		if (it.value() && it.value()->isExpanded())
		{
			expandedIds.insert(it.key());
		}
	}

	QSet<qulonglong> selectedIds;
	for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
	{
		if (const std::shared_ptr<GameObject> gameObject = weakGameObject.lock())
		{
			selectedIds.insert(gameObject->GetUniqueId());
		}
	}

	QSignalBlocker blocker(m_tree);
	m_tree->clear();
	m_items.clear();

	for (const std::shared_ptr<GameObject>& gameObject : GameplayManager::gameObjects)
	{
		if (gameObject && gameObject->GetParent().lock() == nullptr)
		{
			AddGameObject(nullptr, gameObject, 0);
		}
	}

	QTreeWidgetItem* firstSelectedItem = nullptr;
	for (auto it = m_items.cbegin(); it != m_items.cend(); ++it)
	{
		QTreeWidgetItem* item = it.value();
		if (!item)
		{
			continue;
		}

		const bool selected = selectedIds.contains(it.key());
		item->setSelected(selected);
		if (selected && !firstSelectedItem)
		{
			firstSelectedItem = item;
		}

		if (expandedIds.contains(it.key()) || (expandedIds.isEmpty() && item->parent() == nullptr))
		{
			item->setExpanded(true);
		}
	}

	if (firstSelectedItem)
	{
		m_tree->setCurrentItem(firstSelectedItem);
		m_tree->scrollToItem(firstSelectedItem);
	}
}

void HierarchyPanel::AddGameObject(QTreeWidgetItem* parentItem, const std::shared_ptr<GameObject>& gameObject, int depth)
{
	// Depth guard: a corrupted parent/child link must not hang the editor.
	if (!gameObject || depth > 128)
	{
		return;
	}

	QTreeWidgetItem* item = parentItem ? new QTreeWidgetItem(parentItem) : new QTreeWidgetItem(m_tree);
	item->setText(0, QString::fromStdString(gameObject->GetName()));
	item->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(gameObject->GetUniqueId()));

	m_items.insert(gameObject->GetUniqueId(), item);

	const uint32_t childCount = gameObject->GetChildrenCount();
	for (uint32_t childIndex = 0; childIndex < childCount; ++childIndex)
	{
		AddGameObject(item, gameObject->GetChild(static_cast<int>(childIndex)).lock(), depth + 1);
	}
}

void HierarchyPanel::SyncSelectionFromEditor()
{
	if (m_refreshing || m_syncingSelection)
	{
		return;
	}
	QScopedValueRollback<bool> syncingGuard(m_syncingSelection, true);

	QSignalBlocker blocker(m_tree);
	m_tree->clearSelection();

	bool missingItem = false;
	QTreeWidgetItem* firstItem = nullptr;
	for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
	{
		const std::shared_ptr<GameObject> gameObject = weakGameObject.lock();
		if (!gameObject)
		{
			continue;
		}

		QTreeWidgetItem* item = m_items.value(gameObject->GetUniqueId(), nullptr);
		if (!item)
		{
			missingItem = true;
			continue;
		}

		item->setSelected(true);
		for (QTreeWidgetItem* parent = item->parent(); parent; parent = parent->parent())
		{
			parent->setExpanded(true);
		}
		if (!firstItem)
		{
			firstItem = item;
		}
	}

	if (firstItem)
	{
		m_tree->setCurrentItem(firstItem, 0, QItemSelectionModel::NoUpdate);
		m_tree->scrollToItem(firstItem);
	}

	if (missingItem)
	{
		// The selection contains an object that is not in the tree yet (new
		// object, scene reload...): rebuild it.
		ScheduleRefresh();
	}
}

void HierarchyPanel::OnTreeSelectionChanged()
{
	if (m_refreshing || m_syncingSelection)
	{
		return;
	}

	const QList<QTreeWidgetItem*> selectedItems = m_tree->selectedItems();
	if (selectedItems.isEmpty())
	{
		QtEditorContext::ClearGameObjectSelection();
		return;
	}

	QScopedValueRollback<bool> syncingGuard(m_syncingSelection, true);

	std::shared_ptr<GameObject> firstGameObject = nullptr;
	for (QTreeWidgetItem* item : selectedItems)
	{
		if (!item)
		{
			continue;
		}

		const qulonglong id = item->data(0, Qt::UserRole).toULongLong();
		const std::shared_ptr<GameObject> gameObject = FindGameObjectById(static_cast<uint64_t>(id));
		if (!gameObject)
		{
			continue;
		}

		if (!firstGameObject)
		{
			firstGameObject = gameObject;
			QtEditorContext::SelectGameObject(gameObject, false);
		}
		else
		{
			QtEditorContext::SelectGameObject(gameObject, true);
		}
	}

	if (!firstGameObject)
	{
		QtEditorContext::ClearGameObjectSelection();
	}
}

void HierarchyPanel::OnContextMenu(const QPoint& position)
{
	QTreeWidgetItem* item = m_tree->itemAt(position);
	if (item && !item->isSelected())
	{
		{
			QSignalBlocker blocker(m_tree);
			m_tree->clearSelection();
			item->setSelected(true);
			m_tree->setCurrentItem(item);
		}
		OnTreeSelectionChanged();
	}

	const bool hasSelection = !Editor::GetSelectedGameObjects().empty();

	QMenu menu(this);
	QAction* createEmptyAction = menu.addAction("Create Empty");
	QAction* createChildAction = menu.addAction("Create Empty Child");
	QAction* createParentAction = menu.addAction("Create Empty Parent");
	menu.addSeparator();
	QAction* destroyAction = menu.addAction("Destroy");

	createChildAction->setEnabled(hasSelection);
	createParentAction->setEnabled(hasSelection);
	destroyAction->setEnabled(hasSelection);

	QAction* chosenAction = menu.exec(m_tree->viewport()->mapToGlobal(position));
	if (!chosenAction)
	{
		return;
	}

	if (chosenAction == createEmptyAction)
	{
		Editor::CreateEmpty();
	}
	else if (chosenAction == createChildAction)
	{
		Editor::CreateEmptyChild();
	}
	else if (chosenAction == createParentAction)
	{
		Editor::CreateEmptyParent();
	}
	else if (chosenAction == destroyAction)
	{
		std::vector<std::shared_ptr<GameObject>> selectedGameObjects;
		for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
		{
			if (const std::shared_ptr<GameObject> gameObject = weakGameObject.lock())
			{
				selectedGameObjects.push_back(gameObject);
			}
		}

		// Do not delete a child whose parent is already in the list: the undo
		// would recreate the child twice with the same ids.
		const std::vector<std::shared_ptr<GameObject>> gameObjectsToDelete = Editor::RemoveChildren(selectedGameObjects);
		for (const std::shared_ptr<GameObject>& gameObject : gameObjectsToDelete)
		{
			CommandManager::AddCommandAndExecute(std::make_shared<InspectorDeleteGameObjectCommand>(*gameObject));
		}
		Editor::ClearSelectedGameObjects();
	}
}

void HierarchyPanel::OnSelectionChanged()
{
	SyncSelectionFromEditor();
}

void HierarchyPanel::OnHistoryChanged()
{
	ScheduleRefresh();
}

void HierarchyPanel::OnSceneChanged()
{
	ScheduleRefresh();
}

void HierarchyPanel::OnGameStateChanged()
{
	ScheduleRefresh();
}
