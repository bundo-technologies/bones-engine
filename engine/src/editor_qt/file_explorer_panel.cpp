// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "file_explorer_panel.h"

#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QVariant>

#include <memory>
#include <string>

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
}

FileExplorerPanel::FileExplorerPanel(QWidget* parent) : QWidget(parent)
{
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_tree = new QTreeWidget(this);
	m_tree->setHeaderHidden(true);
	m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_tree->setContextMenuPolicy(Qt::NoContextMenu);
	m_tree->setUniformRowHeights(true);
	layout->addWidget(m_tree);

	QObject::connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int column) { OnItemClicked(item, column); });
	QObject::connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) { OnItemDoubleClicked(item, column); });

	ProjectManager::GetProjectLoadedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetProjectUnloadedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetOnProjectDirectoryChangedEvent().Bind(&FileExplorerPanel::OnProjectChanged, this);

	ScheduleRefresh();
}

FileExplorerPanel::~FileExplorerPanel()
{
	ProjectManager::GetProjectLoadedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetProjectUnloadedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
	ProjectManager::GetOnProjectDirectoryChangedEvent().Unbind(&FileExplorerPanel::OnProjectChanged, this);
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

	QSignalBlocker blocker(m_tree);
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

	AddDirectory(rootItem, rootDirectory, 0);
	rootItem->setExpanded(true);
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
	}
}

void FileExplorerPanel::OnItemClicked(QTreeWidgetItem* item, int column)
{
	(void)column;
	if (!item || m_refreshing)
	{
		return;
	}

	const ExplorerItemKind kind = static_cast<ExplorerItemKind>(item->data(0, ItemKindRole).toInt());
	if (kind != ExplorerItemKind::File)
	{
		return;
	}

	const uint64_t fileId = static_cast<uint64_t>(item->data(0, ItemIdRole).toULongLong());
	const std::shared_ptr<FileReference> fileReference = ProjectManager::GetFileReferenceById(fileId);
	if (fileReference)
	{
		Editor::SetSelectedFileReference(fileReference);
	}
}

void FileExplorerPanel::OnItemDoubleClicked(QTreeWidgetItem* item, int column)
{
	(void)column;
	if (!item || m_refreshing)
	{
		return;
	}

	const ExplorerItemKind kind = static_cast<ExplorerItemKind>(item->data(0, ItemKindRole).toInt());
	if (kind != ExplorerItemKind::File)
	{
		return;
	}

	const uint64_t fileId = static_cast<uint64_t>(item->data(0, ItemIdRole).toULongLong());
	const std::shared_ptr<FileReference> fileReference = ProjectManager::GetFileReferenceById(fileId);
	if (!fileReference || fileReference->GetFileType() != FileType::File_Scene)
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

void FileExplorerPanel::OnProjectChanged()
{
	ScheduleRefresh();
}
