// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "qt_editor_context.h"

#include <cctype>
#include <vector>

#include <QTimer>
#include <QWidget>

#include <editor/editor.h>
#include <engine/file_system/file_reference.h>
#include <engine/game_elements/gameobject.h>

namespace QtEditorContext
{
	std::shared_ptr<GameObject> GetSingleSelectedGameObject()
	{
		const std::vector<std::weak_ptr<GameObject>>& selected = Editor::GetSelectedGameObjects();
		if (selected.size() != 1)
		{
			return nullptr;
		}
		return selected[0].lock();
	}

	std::shared_ptr<FileReference> GetSelectedFile()
	{
		return Editor::GetSelectedFileReference();
	}

	bool IsGameObjectSelected(const std::shared_ptr<GameObject>& gameObject)
	{
		if (!gameObject)
		{
			return false;
		}
		return Editor::IsInSelectedGameObjects(gameObject);
	}

	void SelectGameObject(const std::shared_ptr<GameObject>& gameObject, bool additive)
	{
		if (!gameObject)
		{
			Editor::SetSelectedGameObject(nullptr);
			return;
		}

		if (additive)
		{
			Editor::AddSelectedGameObject(gameObject);
		}
		else
		{
			Editor::SetSelectedGameObject(gameObject);
		}
	}

	void ClearGameObjectSelection()
	{
		Editor::SetSelectedGameObject(nullptr);
	}

	void ScheduleDeferred(QWidget* owner, std::function<void()> callback)
	{
		if (!owner || !callback)
		{
			return;
		}
		QTimer::singleShot(0, owner, callback);
	}

	std::string PrettyVariableName(const std::string& variableName)
	{
		std::string result;
		result.reserve(variableName.size() + 4);
		for (size_t i = 0; i < variableName.size(); ++i)
		{
			const unsigned char character = static_cast<unsigned char>(variableName[i]);
			if (i == 0)
			{
				result.push_back(static_cast<char>(std::toupper(character)));
			}
			else
			{
				if (std::isupper(character) && !std::isupper(static_cast<unsigned char>(variableName[i - 1])))
				{
					result.push_back(' ');
				}
				result.push_back(static_cast<char>(character));
			}
		}
		return result;
	}
}
