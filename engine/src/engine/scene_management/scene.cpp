// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "scene.h"

#include <engine/asset_management/asset_manager.h>

#if defined(BONES_ZIG_SCENE)
#include "../../../zig/scene.h"
#endif

Scene::Scene()
{
}

Scene::~Scene()
{
#if defined(BONES_ZIG_SCENE)
	if (m_zigSceneHandle != 0)
	{
		bz_scene_unregister(m_zigSceneHandle);
		m_zigSceneHandle = 0;
	}
#endif
}

ReflectiveData Scene::GetReflectiveData()
{
	ReflectiveData reflectedVariables;
	return reflectedVariables;
}

ReflectiveData Scene::GetMetaReflectiveData([[maybe_unused]] AssetPlatform platform)
{
	ReflectiveData reflectedVariables;
	return reflectedVariables;
}

std::shared_ptr<Scene> Scene::MakeScene()
{
	std::shared_ptr<Scene> newFileRef = std::make_shared<Scene>();
	AssetManager::AddFileReference(newFileRef);
	return newFileRef;
}