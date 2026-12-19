// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "hierarchy_panel.h"

#include "qt_editor_context.h"

#include <QAction>
#include <QDropEvent>
#include <QItemSelectionModel>
#include <QLineEdit>
#include <QMenu>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QVariant>

#include <functional>
#include <vector>

#include <editor/command/command_manager.h>
#include <editor/command/commands/delete.h>
#include <editor/command/commands/modify.h>
#include <editor/editor.h>
#include <engine/event_system/event_system.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/scene_management/scene_manager.h>

namespace
{
	/**
	 * @brief QTreeWidget that forwards drops to the panel instead of moving
	 * the items itself. The engine is the source of truth and rebuilds the
	 * tree from the command history.
	 */
	class QtHierarchyTreeWidget : public QTreeWidget
	{
	public:
		explicit QtHierarchyTreeWidget(QWidget* parent = nullptr) : QTreeWidget(parent) {}

		std::function<bool(QDropEvent*)> onDrop;

	protected:
		void dropEvent(QDropEvent* event) override
		{
			if (onDrop && onDrop(event))
			{
				event->setDropAction(Qt::MoveAction);
				event->accept();
				return;
			}
			event->ignore();
		}
	};
}

HierarchyPanel::HierarchyPanel(QWidget* parent) : QWidget(parent)
{
	setObjectName("HierarchyPanel");
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	QtHierarchyTreeWidget* tree = new QtHierarchyTreeWidget(this);
	m_tree = tree;
	tree->onDrop = [this](QDropEvent* event) { return HandleDrop(event); };
	m_tree->setHeaderHidden(true);
	m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	m_tree->setUniformRowHeights(true);
	m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_tree->setTextElideMode(Qt::ElideMiddle);
	// Double click is used for inline rename, keep the expand arrow for expansion.
	m_tree->setExpandsOnDoubleClick(false);
	m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed);
	m_tree->setDragEnabled(true);
	m_tree->setAcceptDrops(true);
	m_tree->setDropIndicatorShown(true);
	m_tree->setDragDropMode(QAbstractItemView::InternalMove);
	m_tree->setDefaultDropAction(Qt::MoveAction);
	m_tree->setDragDropOverwriteMode(false);
	layout->addWidget(m_tree);

	QObject::connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() { OnTreeSelectionChanged(); });
	QObject::connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) { OnItemDoubleClicked(item, column); });
	QObject::connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) { OnItemChanged(item, column); });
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

bool HierarchyPanel::IsRenaming() const
{
	// QAbstractItemView::state() is protected; the inline editor is a
	// QLineEdit child of the viewport while it is open.
	return m_tree && m_tree->viewport()->findChild<QLineEdit*>() != nullptr;
}

void HierarchyPanel::ScheduleRefresh()
{
	if (m_refreshScheduled)
	{
		return;
	}

	m_refreshScheduled = true;
	// Do not rebuild the tree while an inline rename editor is open: the
	// editor widget would be destroyed under the user. Retry shortly.
	const int delay = IsRenaming() ? 100 : 0;
	QTimer::singleShot(delay, this, [this]()
		{
			m_refreshScheduled = false;
			if (IsRenaming())
			{
				ScheduleRefresh();
				return;
			}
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

	// Keep the user's expansion state across rebuilds. Read it from the live
	// tree, never from m_items: a Qt-internal move can delete items behind our
	// back and leave stale pointers in the index.
	QSet<qulonglong> expandedIds;
	for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
	{
		QTreeWidgetItem* item = *it;
		if (item && item->isExpanded())
		{
			expandedIds.insert(item->data(0, Qt::UserRole).toULongLong());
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
	item->setFlags(item->flags() | Qt::ItemIsEditable);

	m_items.insert(gameObject->GetUniqueId(), item);

	const uint32_t childCount = gameObject->GetChildrenCount();
	for (uint32_t childIndex = 0; childIndex < childCount; ++childIndex)
	{
		AddGameObject(item, gameObject->GetChild(static_cast<int>(childIndex)).lock(), depth + 1);
	}
}

void HierarchyPanel::SyncSelectionFromEditor()
{
	if (m_refreshing || m_syncingSelection || IsRenaming())
	{
		return;
	}
	QScopedValueRollback<bool> syncingGuard(m_syncingSelection, true);

	// The tree may have been mutated by Qt's own drag/drop code; rebuild the
	// id -> item index from the live tree before dereferencing anything.
	m_items.clear();
	for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
	{
		QTreeWidgetItem* item = *it;
		if (item)
		{
			m_items.insert(item->data(0, Qt::UserRole).toULongLong(), item);
		}
	}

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

void HierarchyPanel::OnItemDoubleClicked(QTreeWidgetItem* item, int column)
{
	if (!item || column != 0 || m_refreshing)
	{
		return;
	}
	m_tree->editItem(item, 0);
}

void HierarchyPanel::OnItemChanged(QTreeWidgetItem* item, int column)
{
	if (!item || column != 0 || m_refreshing || m_syncingSelection)
	{
		return;
	}

	const qulonglong id = item->data(0, Qt::UserRole).toULongLong();
	const std::shared_ptr<GameObject> gameObject = FindGameObjectById(static_cast<uint64_t>(id));
	if (!gameObject)
	{
		return;
	}

	std::string& currentName = gameObject->GetName();
	const std::string newName = item->text(0).toStdString();
	if (newName.empty())
	{
		QSignalBlocker blocker(m_tree);
		item->setText(0, QString::fromStdString(currentName));
		return;
	}
	if (newName == currentName)
	{
		return;
	}

	ReflectiveDataToDraw dataToDraw;
	dataToDraw.ownerType = ReflectiveDataToDraw::OwnerTypeEnum::GameObject;
	dataToDraw.ownerUniqueId = gameObject->GetUniqueId();
	dataToDraw.platform = AssetPlatform::AP_Standalone;
	ReflectiveData rootData = static_cast<Reflective&>(*gameObject).GetReflectiveData();
	dataToDraw.currentEntry = ReflectionUtils::GetReflectiveEntryByName(rootData, "name");
	dataToDraw.reflectiveDataStack.push_back(rootData);

	std::string newValue = newName;
	auto command = std::make_shared<ReflectiveChangeValueCommand<std::string>>(dataToDraw, &currentName, currentName, newValue);
	CommandManager::AddCommandAndExecute(command);
}

bool HierarchyPanel::HandleDrop(QDropEvent* event)
{
	if (!event || m_refreshing || IsRenaming())
	{
		return false;
	}

	// Only one GameObject is moved per drop for now; multi-selection drags
	// stay in the tree untouched.
	std::shared_ptr<GameObject> droppedGameObject = nullptr;
	for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
	{
		if (const std::shared_ptr<GameObject> gameObject = weakGameObject.lock())
		{
			droppedGameObject = gameObject;
			break;
		}
	}
	if (!droppedGameObject)
	{
		return false;
	}

	QTreeWidgetItem* targetItem = m_tree->itemAt(event->position().toPoint());
	if (!targetItem)
	{
		// Dropped below the tree: move to the scene root.
		Editor::MoveGameObject(droppedGameObject, nullptr, -1);
		return true;
	}

	const qulonglong targetId = targetItem->data(0, Qt::UserRole).toULongLong();
	const std::shared_ptr<GameObject> targetGameObject = FindGameObjectById(static_cast<uint64_t>(targetId));
	if (!targetGameObject || targetGameObject == droppedGameObject)
	{
		return false;
	}

	const QRect itemRect = m_tree->visualItemRect(targetItem);
	const int dropY = event->position().toPoint().y();
	const int edge = itemRect.height() / 4;
	GameObjectMoveMode mode = GameObjectMoveMode::Reparent;
	if (dropY < itemRect.top() + edge)
	{
		mode = GameObjectMoveMode::Before;
	}
	else if (dropY > itemRect.bottom() - edge)
	{
		mode = GameObjectMoveMode::After;
	}

	Editor::MoveGameObject(droppedGameObject, targetGameObject, mode);
	return true;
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
	QAction* renameAction = menu.addAction("Rename");
	QAction* moveToRootAction = menu.addAction("Move To Root");
	QAction* destroyAction = menu.addAction("Destroy");

	bool hasNonRootSelection = false;
	for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
	{
		const std::shared_ptr<GameObject> gameObject = weakGameObject.lock();
		if (gameObject && gameObject->GetParent().lock())
		{
			hasNonRootSelection = true;
			break;
		}
	}

	createChildAction->setEnabled(hasSelection);
	createParentAction->setEnabled(hasSelection);
	renameAction->setEnabled(Editor::GetSelectedGameObjects().size() == 1);
	moveToRootAction->setEnabled(hasNonRootSelection);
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
	else if (chosenAction == renameAction)
	{
		if (QTreeWidgetItem* currentItem = m_tree->currentItem())
		{
			m_tree->editItem(currentItem, 0);
		}
	}
	else if (chosenAction == moveToRootAction)
	{
		std::vector<std::shared_ptr<GameObject>> selectedGameObjects;
		for (const std::weak_ptr<GameObject>& weakGameObject : Editor::GetSelectedGameObjects())
		{
			if (const std::shared_ptr<GameObject> gameObject = weakGameObject.lock())
			{
				selectedGameObjects.push_back(gameObject);
			}
		}

		// Only move the top-most selected objects, a child moved out of its
		// selected parent is still handled by the parent's own move.
		const std::vector<std::shared_ptr<GameObject>> gameObjectsToMove = Editor::RemoveChildren(selectedGameObjects);
		for (const std::shared_ptr<GameObject>& gameObject : gameObjectsToMove)
		{
			Editor::MoveGameObject(gameObject, nullptr, -1);
		}
	}
	else if (chosenAction == destroyAction)
	{
		Editor::DeleteSelectedGameObjects();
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
