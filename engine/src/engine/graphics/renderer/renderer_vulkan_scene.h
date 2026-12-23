// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Camera;
class MeshRenderer;

/**
* @brief [Internal] Offscreen Vulkan renderer for the smoke scene.
*
* Reuses the engine's Vulkan RHI device and the generated standard {vulkan}
* SPIR-V blobs. It owns an offscreen colour+depth target, one pipeline with
* the standard descriptor bindings (0 LightBlock, 1 FrameUniforms, 2 texture),
* the uniform buffers and a small white texture.
*
* The renderer is independent from the OpenGL renderer: the scene is still
* loaded and validated by the regular smoke flow, and this class draws the
* same mesh/transform/camera/lights through Vulkan for the readback check.
*/
class VulkanSceneRenderer
{
public:
	VulkanSceneRenderer();
	~VulkanSceneRenderer();

	VulkanSceneRenderer(const VulkanSceneRenderer&) = delete;
	VulkanSceneRenderer& operator=(const VulkanSceneRenderer&) = delete;

	/**
	* @brief Create the Vulkan device and the offscreen resources.
	*/
	bool Initialize(int width, int height, std::string& errorOut);

	/**
	* @brief Draw the given mesh renderers with their real transforms, the
	* given camera and the scene lights.
	*
	* Every submesh is recorded as its own indexed draw with a dedicated
	* FrameUniforms buffer, so a draw never overwrites another draw's uniforms.
	*/
	bool DrawScene(const std::vector<MeshRenderer*>& meshRenderers, Camera& camera, std::string& errorOut);

	/**
	* @brief Copy the colour target to CPU memory (RGBA8).
	*/
	bool Readback(std::vector<unsigned char>& pixels, std::string& errorOut);

	[[nodiscard]] int GetWidth() const;
	[[nodiscard]] int GetHeight() const;

	/**
	* @brief Luminance of the centre region, matching the OpenGL smoke check
	* (45%..55% of the image, sampled every 2 pixels).
	*/
	static double ComputeCenterLuminance(const std::vector<unsigned char>& pixels, int width, int height);

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
