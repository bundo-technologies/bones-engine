// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <cstddef>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

/**
* @brief std140 layout of the FrameUniforms block shared by the GL shaders.
*
* The GLSL block is anonymous, so the member names stay global in the shaders:
*
* layout(std140) uniform FrameUniforms
* {
*     mat4 MVP;
*     mat4 model;
*     mat4 normalMatrix;
*     vec4 color;
*     vec2 tiling;
*     vec2 offset;
*     vec3 ambientLight;
* };
*
* mat4 is used for the normal matrix on purpose: a std140 mat3 stores one vec4
* per column, which a C++ glm::mat3 does not match.
*/
struct alignas(16) FrameUniforms
{
	glm::mat4 MVP = glm::mat4(1.0f);
	glm::mat4 model = glm::mat4(1.0f);
	glm::mat4 normalMatrix = glm::mat4(1.0f);
	glm::vec4 color = glm::vec4(1.0f);
	glm::vec2 tiling = glm::vec2(1.0f);
	glm::vec2 offset = glm::vec2(0.0f);
	glm::vec4 ambientLight = glm::vec4(0.0f); // xyz used, w is padding
};

static_assert(offsetof(FrameUniforms, MVP) == 0, "std140 mismatch for MVP");
static_assert(offsetof(FrameUniforms, model) == 64, "std140 mismatch for model");
static_assert(offsetof(FrameUniforms, normalMatrix) == 128, "std140 mismatch for normalMatrix");
static_assert(offsetof(FrameUniforms, color) == 192, "std140 mismatch for color");
static_assert(offsetof(FrameUniforms, tiling) == 208, "std140 mismatch for tiling");
static_assert(offsetof(FrameUniforms, offset) == 216, "std140 mismatch for offset");
static_assert(offsetof(FrameUniforms, ambientLight) == 224, "std140 mismatch for ambientLight");
static_assert(sizeof(FrameUniforms) == 240, "std140 mismatch for the FrameUniforms size");
