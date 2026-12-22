// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "shader_vulkan.h"

#include "shader_vulkan_data.h"

#include <engine/debug/debug.h>
#include <engine/file_system/file.h>

namespace
{
	std::string ShaderBaseName(const std::string& fileName)
	{
		const size_t dot = fileName.find('.');
		return dot == std::string::npos ? fileName : fileName.substr(0, dot);
	}
}

void ShaderVulkan::Load(const LoadOptions& loadOptions)
{
	(void)loadOptions;
	// The {vulkan} sections are read synchronously when the file finishes loading.
}

void ShaderVulkan::OnLoadFileReferenceFinished()
{
	const std::string path = m_file ? m_file->GetPath() : std::string();
	const std::string vertexCode = GetShaderCodeVulkan(ShaderType::Vertex_Shader);
	const std::string fragmentCode = GetShaderCodeVulkan(ShaderType::Fragment_Shader);
	if (vertexCode.empty() || fragmentCode.empty())
	{
		Debug::PrintError("[ShaderVulkan] No {vulkan} section for " + path, true);
		m_fileStatus = FileStatus::FileStatus_Failed;
		return;
	}
	m_vulkanVertexCode = vertexCode;
	m_vulkanFragmentCode = fragmentCode;

	const std::string baseName = ShaderBaseName(m_file ? m_file->GetFileName() : std::string());
	if (!FindBlob(baseName, true, m_vertexSpirv) || !FindBlob(baseName, false, m_fragmentSpirv)
		|| !IsValidSpirv(m_vertexSpirv) || !IsValidSpirv(m_fragmentSpirv))
	{
		Debug::PrintError("[ShaderVulkan] Missing or invalid SPIR-V for " + path, true);
		m_fileStatus = FileStatus::FileStatus_Failed;
		return;
	}

	m_fileStatus = FileStatus::FileStatus_Loaded;
}

void ShaderVulkan::CreateShader(Shader::ShaderType type)
{
	(void)type;
}

bool ShaderVulkan::Use()
{
	return false;
}

void ShaderVulkan::SetShaderCameraPosition() {}
void ShaderVulkan::SetShaderCameraPositionCanvas() {}
void ShaderVulkan::SetShaderProjection() {}
void ShaderVulkan::SetShaderProjectionCanvas() {}
void ShaderVulkan::SetShaderModel(const glm::mat4&, const glm::mat3&, const glm::mat4&) {}
void ShaderVulkan::SetShaderModel(const Vector3&, const Vector3&, const Vector3&) {}
void ShaderVulkan::SetShaderOffsetAndTiling(const Vector2&, const Vector2&) {}
void ShaderVulkan::SetAlphaThreshold(float) {}
void ShaderVulkan::SetLightIndices(const LightsIndices&) {}
void ShaderVulkan::SetShaderAttribut(const std::string&, const Vector4&) {}
void ShaderVulkan::SetShaderAttribut(const std::string&, const Vector3&) {}
void ShaderVulkan::SetShaderAttribut(const std::string&, const Vector2&) {}
void ShaderVulkan::SetShaderAttribut(const std::string&, float) {}
void ShaderVulkan::SetShaderAttribut(const std::string&, int) {}
void ShaderVulkan::UpdateLights() {}
void ShaderVulkan::Link() {}
void ShaderVulkan::SetPointLightData(const Light&, const int) {}
void ShaderVulkan::SetDirectionalLightData(const Light&, const int) {}
void ShaderVulkan::SetAmbientLightData(const Vector3&) {}
void ShaderVulkan::SetSpotLightData(const Light&, const int) {}

bool ShaderVulkan::Compile(const std::string& filePath, ShaderType type)
{
	// Vulkan ships precompiled SPIR-V; keep the source for debugging only.
	if (type == ShaderType::Vertex_Shader)
		m_vulkanVertexCode = filePath;
	else
		m_vulkanFragmentCode = filePath;
	return !filePath.empty();
}

bool ShaderVulkan::FindBlob(const std::string& shaderName, const bool vertex, SpirvBlob& blob)
{
	const std::string key = shaderName + (vertex ? "_vertex" : "_fragment");
#define SHADER_VULKAN_BLOB(name) if (key == #name) { blob.data = ShaderVulkanData::name; blob.size = ShaderVulkanData::name##Size; return true; }
	SHADER_VULKAN_BLOB(standard_vertex)
	SHADER_VULKAN_BLOB(standard_fragment)
	SHADER_VULKAN_BLOB(unlit_vertex)
	SHADER_VULKAN_BLOB(unlit_fragment)
#undef SHADER_VULKAN_BLOB
	return false;
}

bool ShaderVulkan::IsValidSpirv(const SpirvBlob& blob)
{
	// SPIR-V magic number, little endian.
	return blob.data != nullptr && blob.size >= sizeof(uint32_t) && blob.size % sizeof(uint32_t) == 0 && blob.data[0] == 0x07230203u;
}

bool ShaderVulkan::ValidateGeneratedData()
{
	struct Entry
	{
		const char* name;
		const uint32_t* data;
		size_t size;
	};

	const Entry entries[] = {
		{ "standard_vertex", ShaderVulkanData::standard_vertex, ShaderVulkanData::standard_vertexSize },
		{ "standard_fragment", ShaderVulkanData::standard_fragment, ShaderVulkanData::standard_fragmentSize },
		{ "unlit_vertex", ShaderVulkanData::unlit_vertex, ShaderVulkanData::unlit_vertexSize },
		{ "unlit_fragment", ShaderVulkanData::unlit_fragment, ShaderVulkanData::unlit_fragmentSize },
	};

	for (const Entry& entry : entries)
	{
		if (!IsValidSpirv(SpirvBlob{ entry.data, entry.size }))
		{
			Debug::PrintError(std::string("[ShaderVulkan] Invalid SPIR-V blob: ") + entry.name, true);
			return false;
		}
	}
	return true;
}
