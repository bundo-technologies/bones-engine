// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <engine/graphics/shader/shader.h>

/**
* @brief [Internal] Vulkan shader file.
*
* The {vulkan} sections of the .shader file are the source of truth and the
* SPIR-V blobs are precompiled data (see engine/tools/gen_vulkan_shaders.py
* and shader_vulkan_data.h). Nothing here needs a Vulkan context: the future
* RendererVulkan consumes the blobs through GetVertexSpirv/GetFragmentSpirv.
*/
class ShaderVulkan : public Shader
{
public:
	struct SpirvBlob
	{
		const uint32_t* data = nullptr;
		size_t size = 0; // bytes
	};

	[[nodiscard]] const SpirvBlob& GetVertexSpirv() const { return m_vertexSpirv; }
	[[nodiscard]] const SpirvBlob& GetFragmentSpirv() const { return m_fragmentSpirv; }

	/**
	* @brief Validate that every embedded blob is SPIR-V (magic and size).
	*
	* Called by the unit test covering the generated Vulkan shader data.
	*/
	[[nodiscard]] static bool ValidateGeneratedData();

protected:
	void Load(const LoadOptions& loadOptions) override;
	void OnLoadFileReferenceFinished() override;
	void CreateShader(Shader::ShaderType type) override;
	bool Use() override;
	void SetShaderCameraPosition() override;
	void SetShaderCameraPositionCanvas() override;
	void SetShaderProjection() override;
	void SetShaderProjectionCanvas() override;
	void SetShaderModel(const glm::mat4& trans, const glm::mat3& normalMatrix, const glm::mat4& mvpMatrix) override;
	void SetShaderModel(const Vector3& position, const Vector3& eulerAngle, const Vector3& scale) override;
	void SetShaderOffsetAndTiling(const Vector2& offset, const Vector2& tiling) override;
	void SetAlphaThreshold(float alphaThreshold) override;
	void SetLightIndices(const LightsIndices& lightsIndices) override;
	void SetShaderAttribut(const std::string& attribut, const Vector4& value) override;
	void SetShaderAttribut(const std::string& attribut, const Vector3& value) override;
	void SetShaderAttribut(const std::string& attribut, const Vector2& value) override;
	void SetShaderAttribut(const std::string& attribut, float value) override;
	void SetShaderAttribut(const std::string& attribut, int value) override;
	void UpdateLights() override;
	void Link() override;
	bool Compile(const std::string& filePath, ShaderType type) override;
	void SetPointLightData(const Light& light, const int index) override;
	void SetDirectionalLightData(const Light& light, const int index) override;
	void SetAmbientLightData(const Vector3& color) override;
	void SetSpotLightData(const Light& light, const int index) override;

private:
	[[nodiscard]] static bool FindBlob(const std::string& shaderName, bool vertex, SpirvBlob& blob);
	[[nodiscard]] static bool IsValidSpirv(const SpirvBlob& blob);

	SpirvBlob m_vertexSpirv;
	SpirvBlob m_fragmentSpirv;
	std::string m_vulkanVertexCode;
	std::string m_vulkanFragmentCode;
};
