// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <cstddef>

#include <glm/vec4.hpp>

#include <engine/constants.h>

/**
* @brief std140 layout of the LightBlock shared by the GL shaders.
*
* Mirrors the GLSL block declared in standard.shader:
*
* layout(std140) uniform LightBlock
* {
*     ivec4 usedLightCounts; // x = point, y = spot, z = directional
*     ivec4 pointLightIndices[MAX_LIGHT_COUNT];
*     ivec4 spotLightIndices[MAX_LIGHT_COUNT];
*     ivec4 directionalLightIndices[MAX_LIGHT_COUNT];
*     PointLight pointLights[MAX_LIGHT_COUNT];
*     SpotLight spotLights[MAX_LIGHT_COUNT];
*     DirectionalLight directionalLights[MAX_LIGHT_COUNT];
* } lightBlock;
*
* A vec3 member of a std140 struct is padded to 16 bytes, which is why every
* light vector is stored as a glm::vec4 here.
*/
struct alignas(16) LightBlock
{
	glm::ivec4 usedLightCounts = glm::ivec4(0);

	glm::ivec4 pointLightIndices[MAX_LIGHT_COUNT] = {};
	glm::ivec4 spotLightIndices[MAX_LIGHT_COUNT] = {};
	glm::ivec4 directionalLightIndices[MAX_LIGHT_COUNT] = {};

	struct PointLightData
	{
		glm::vec4 position = glm::vec4(0.0f);
		glm::vec4 color = glm::vec4(0.0f);
		glm::vec4 lightData = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
	};
	PointLightData pointLights[MAX_LIGHT_COUNT] = {};

	struct SpotLightData
	{
		glm::vec4 position = glm::vec4(0.0f);
		glm::vec4 direction = glm::vec4(0.0f);
		glm::vec4 color = glm::vec4(0.0f);
		glm::vec4 lightData = glm::vec4(0.0f);
	};
	SpotLightData spotLights[MAX_LIGHT_COUNT] = {};

	struct DirectionalLightData
	{
		glm::vec4 direction = glm::vec4(0.0f);
		glm::vec4 color = glm::vec4(0.0f);
	};
	DirectionalLightData directionalLights[MAX_LIGHT_COUNT] = {};
};

static_assert(offsetof(LightBlock, usedLightCounts) == 0, "std140 mismatch for usedLightCounts");
static_assert(offsetof(LightBlock, pointLightIndices) == 16, "std140 mismatch for pointLightIndices");
static_assert(offsetof(LightBlock, spotLightIndices) == 16 + MAX_LIGHT_COUNT * 16, "std140 mismatch for spotLightIndices");
static_assert(offsetof(LightBlock, directionalLightIndices) == 16 + MAX_LIGHT_COUNT * 32, "std140 mismatch for directionalLightIndices");
static_assert(offsetof(LightBlock, pointLights) == 16 + MAX_LIGHT_COUNT * 48, "std140 mismatch for pointLights");
static_assert(offsetof(LightBlock, spotLights) == 16 + MAX_LIGHT_COUNT * 48 + MAX_LIGHT_COUNT * 48, "std140 mismatch for spotLights");
static_assert(offsetof(LightBlock, directionalLights) == 16 + MAX_LIGHT_COUNT * 48 + MAX_LIGHT_COUNT * 48 + MAX_LIGHT_COUNT * 64, "std140 mismatch for directionalLights");
static_assert(sizeof(LightBlock) == 16 + MAX_LIGHT_COUNT * 48 + MAX_LIGHT_COUNT * 48 + MAX_LIGHT_COUNT * 64 + MAX_LIGHT_COUNT * 32, "std140 mismatch for the LightBlock size");
