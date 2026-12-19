// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "file_explorer_panel.h"

#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QVariant>

#include <editor/editor.h>
#include <engine/asset_management/project_manager.h>
#include <engine/event_system/event_system.h>
#include <engine/file_system/file.h>
#include <engine/file_system/file_reference.h>
#include <engine/file_system/file_type.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/scene_management/scene.h>
#include <engine/scene_management/scene_manager.h>

namespace
{
	constexpr int ItemKindRole = Qt::UserRole;
	constexpr int ItemIdRole = Qt::UserRole + 1;

	enum class ExplorerItemKind
	{
		Directory = 0,
		File = 1,
	};

	ExplorerItemKind GetItemKind(QTreeWidgetItem* item)
	{
		if (!item)
		{
			return ExplorerItemKind::Directory;
		}
		return static_cast<ExplorerItemKind>(item->data(0, ItemKindRole).toInt());
	}
}

FileExplorerPanel::FileExplorerPanel(QWidget* parent) : QWidget(parent)
{
	setObjectName("FileExplorerPanel");
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_tree = new QTreeWidget(this);
	m_tree->setHeaderHidden(true);
	m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_tree->setContextMenuPolicy(Qt::NoContextMenu);
	m_tree->setUniformRowHeights(true);
	m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_tree->setTextElideMode(Qt::ElideMiddle);
	layout->addWidget(m_tree);

	// Use the selection instead of itemClicked: it also works for keyboard
	// navigation and when the clicked item was already the selected one.
	QObject::connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() { OnTreeSelectionChanged(); });
	QObject::connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) { OnItemDoubleClicked(item, column); });

	ProjectManager::GetProjectLoadedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetProjectUnloadedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetOnProjectDirectoryChangedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);
	Editor::GetOnSelectionChangedEvent().Bind(&FileExplorerPanel::OnEditorSelectionChanged, this);

	ScheduleRefresh();
}

FileExplorerPanel::~FileExplorerPanel()
{
	ProjectManager::GetProjectLoadedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetProjectUnloadedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetOnProjectDirectoryChangedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
	Editor::GetOnSelectionChangedEvent().Unbind(&FileExplorerPanel::OnEditorSelectionChanged, this);
}

void FileExplorerPanel::ScheduleRefresh()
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

void FileExplorerPanel::Refresh()
{
	if (m_refreshing)
	{
		return;
	}
	QScopedValueRollback<bool> refreshingGuard(m_refreshing, true);

	QSet<qulonglong> expandedDirectoryIds;
	for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
	{
		QTreeWidgetItem* item = *it;
		if (item && item->isExpanded() && GetItemKind(item) == ExplorerItemKind::Directory)
		{
			expandedDirectoryIds.insert(item->data(0, ItemIdRole).toULongLong());
		}
	}

	const std::shared_ptr<FileReference> selectedFile = Editor::GetSelectedFileReference();

	QSignalBlocker blocker(m_tree);
	m_itemFiles.clear();
	m_itemDirectories.clear();
	m_tree->clear();

	const std::shared_ptr<ProjectDirectory> rootDirectory = ProjectManager::GetProjectDirectory();
	if (!rootDirectory)
	{
		return;
	}

	QTreeWidgetItem* rootItem = new QTreeWidgetItem(m_tree);
	std::string rootName = rootDirectory->GetFolderName();
	if (rootName.empty())
	{
		rootName = "Project";
	}
	rootItem->setText(0, QString::fromStdString(rootName));
	rootItem->setData(0, ItemKindRole, static_cast<int>(ExplorerItemKind::Directory));
	rootItem->setData(0, ItemIdRole, QVariant::fromValue<qulonglong>(rootDirectory->uniqueId));
	m_itemDirectories[rootItem] = rootDirectory;

	AddDirectory(rootItem, rootDirectory, 0);

	for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
	{
		QTreeWidgetItem* item = *it;
		if (!item || GetItemKind(item) != ExplorerItemKind::Directory)
		{
			continue;
		}

		const qulonglong id = item->data(0, ItemIdRole).toULongLong();
		if (item->parent() == nullptr || expandedDirectoryIds.contains(id))
		{
			item->setExpanded(true);
		}
	}

	// Keep the highlighted file in sync with the Editor selection after a
	// rebuild (project directory refresh, scene change...).
	if (selectedFile)
	{
		QTreeWidgetItem* selectedItem = FindFileItem(selectedFile);
		if (selectedItem)
		{
			for (QTreeWidgetItem* parent = selectedItem->parent(); parent; parent = parent->parent())
			{
				parent->setExpanded(true);
			}
			selectedItem->setSelected(true);
			m_tree->setCurrentItem(selectedItem, 0, QItemSelectionModel::NoUpdate);
			m_tree->scrollToItem(selectedItem);
		}
	}
}

void FileExplorerPanel::AddDirectory(QTreeWidgetItem* parentItem, const std::shared_ptr<ProjectDirectory>& directory, int depth)
{
	// Depth guard against a corrupted project directory graph.
	if (!parentItem || !directory || depth > 128)
	{
		return;
	}

	for (const std::shared_ptr<ProjectDirectory>& subdirectory : directory->subdirectories)
	{
		if (!subdirectory)
		{
			continue;
		}

		QTreeWidgetItem* item = new QTreeWidgetItem(parentItem);
		item->setText(0, QString::fromStdString(subdirectory->GetFolderName()));
		item->setData(0, ItemKindRole, static_cast<int>(ExplorerItemKind::Directory));
		item->setData(0, ItemIdRole, QVariant::fromValue<qulonglong>(subdirectory->uniqueId));
		m_itemDirectories[item] = subdirectory;
		AddDirectory(item, subdirectory, depth + 1);
	}

	for (const std::shared_ptr<FileReference>& fileReference : directory->files)
	{
		if (!fileReference)
		{
			continue;
		}

		const std::shared_ptr<File>& file = fileReference->GetFile();
		const QString fileName = file
			? QString::fromStdString(file->GetFileName() + file->GetFileExtension())
			: QString("File %1").arg(static_cast<qulonglong>(fileReference->GetFileId()));

		QTreeWidgetItem* item = new QTreeWidgetItem(parentItem);
		item->setText(0, fileName);
		item->setData(0, ItemKindRole, static_cast<int>(ExplorerItemKind::File));
		item->setData(0, ItemIdRole, QVariant::fromValue<qulonglong>(fileReference->GetFileId()));
		m_itemFiles[item] = fileReference;
	}
}

void FileExplorerPanel::OnTreeSelectionChanged()
{
	if (m_refreshing || m_syncingSelection)
	{
		return;
	}

	const QList<QTreeWidgetItem*> selectedItems = m_tree->selectedItems();
	if (selectedItems.isEmpty())
	{
		return;
	}

	const auto itemFiles = m_itemFiles.find(selectedItems.first());
	if (itemFiles == m_itemFiles.end() || !itemFiles->second)
	{
		return;
	}

	if (Editor::GetSelectedFileReference() == itemFiles->second)
	{
		return;
	}
	Editor::SetSelectedFileReference(itemFiles->second);
}

void FileExplorerPanel::OnItemDoubleClicked(QTreeWidgetItem* item, int column)
{
	(void)column;
	if (!item || m_refreshing)
	{
		return;
	}

	const auto itemDirectory = m_itemDirectories.find(item);
	if (itemDirectory != m_itemDirectories.end() && itemDirectory->second)
	{
		// Files of a folder are only loaded when it becomes the current
		// project directory (same behaviour as the ImGui file explorer).
		Editor::SetCurrentProjectDirectory(itemDirectory->second);
		ScheduleRefresh();
		return;
	}

	const auto itemFiles = m_itemFiles.find(item);
	if (itemFiles == m_itemFiles.end() || !itemFiles->second)
	{
		return;
	}

	const std::shared_ptr<FileReference> fileReference = itemFiles->second;
	if (fileReference->GetFileType() != FileType::File_Scene)
	{
		return;
	}

	if (GameplayManager::GetGameState() != GameState::Stopped)
	{
		return;
	}

	const std::shared_ptr<Scene> scene = std::dynamic_pointer_cast<Scene>(fileReference);
	if (scene)
	{
		SceneManager::LoadScene(scene);
	}
}

void FileExplorerPanel::OnEditorSelectionChanged()
{
	if (m_refreshing || m_syncingSelection)
	{
		return;
	}
	QScopedValueRollback<bool> syncingGuard(m_syncingSelection, true);

	QSignalBlocker blocker(m_tree);
	m_tree->clearSelection();
	m_tree->setCurrentItem(nullptr);

	const std::shared_ptr<FileReference> fileReference = Editor::GetSelectedFileReference();
	if (!fileReference)
	{
		return;
	}

	QTreeWidgetItem* item = FindFileItem(fileReference);
	if (!item)
	{
		// The tree does not contain the file yet (project still loading...):
		// rebuild it and let Refresh restore the selection.
		ScheduleRefresh();
		return;
	}

	for (QTreeWidgetItem* parent = item->parent(); parent; parent = parent->parent())
	{
		parent->setExpanded(true);
	}
	item->setSelected(true);
	m_tree->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
	m_tree->scrollToItem(item);
}

void FileExplorerPanel::OnProjectChanged()
{
	ScheduleRefresh();
}

QTreeWidgetItem* FileExplorerPanel::FindFileItem(const std::shared_ptr<FileReference>& fileReference) const
{
	if (!fileReference)
	{
		return nullptr;
	}

	for (const auto& itemFile : m_itemFiles)
	{
		if (itemFile.second == fileReference)
		{
			return itemFile.first;
		}
	}
	return nullptr;
}
