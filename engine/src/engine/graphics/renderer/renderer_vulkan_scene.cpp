// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "renderer_vulkan_scene.h"

#if defined(BONES_VULKAN)

#include <cstring>
#include <limits>

#include <glm/gtc/matrix_inverse.hpp>

#include <engine/asset_management/asset_manager.h>
#include <engine/debug/debug.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/transform.h>
#include <engine/graphics/3d_graphics/mesh_data.h>
#include <engine/graphics/3d_graphics/mesh_renderer.h>
#include <engine/graphics/camera.h>
#include <engine/graphics/graphics.h>
#include <engine/graphics/material.h>
#include <engine/graphics/rhi/rhi_vulkan.h>
#include <engine/graphics/shader/frame_uniforms.h>
#include <engine/graphics/shader/light_block.h>
#include <engine/graphics/shader/shader_vulkan_data.h>
#include <engine/lighting/lighting.h>

namespace
{
	float ReadFloat(const char* base, const size_t offset)
	{
		float value = 0.0f;
		std::memcpy(&value, base + offset, sizeof(value));
		return value;
	}

	uint32_t ReadUint32(const char* base, const size_t offset)
	{
		uint32_t value = 0;
		std::memcpy(&value, base + offset, sizeof(value));
		return value;
	}

	bool Is32BitPosition(const VertexElement element)
	{
		return (element & VertexElement::POSITION_32_BITS) == VertexElement::POSITION_32_BITS;
	}

	bool Is32BitNormal(const VertexElement element)
	{
		return (element & VertexElement::NORMAL_32_BITS) == VertexElement::NORMAL_32_BITS;
	}

	bool Is32BitUv(const VertexElement element)
	{
		return (element & VertexElement::UV_32_BITS) == VertexElement::UV_32_BITS;
	}

	/**
	 * @brief Convert the submesh's native interleaved vertices to the layout
	 * expected by the standard Vulkan vertex shader:
	 * position(3) normal(3) texcoord(2) color(4).
	 */
	bool BuildCanonicalVertices(const MeshData::SubMesh& subMesh, std::vector<float>& vertices, std::string& errorOut)
	{
		const VertexDescriptor& descriptor = subMesh.m_vertexDescriptor;
		const int32_t positionIndex = static_cast<int32_t>(descriptor.GetPositionIndex());
		const int32_t normalIndex = static_cast<int32_t>(descriptor.GetNormalIndex());
		const int32_t uvIndex = static_cast<int32_t>(descriptor.GetUvIndex());
		const int32_t colorIndex = static_cast<int32_t>(descriptor.GetColorIndex());

		if (positionIndex < 0)
		{
			errorOut = "The smoke mesh has no position attribute";
			return false;
		}
		if (!Is32BitPosition(descriptor.GetElementFromIndex(positionIndex)))
		{
			errorOut = "The smoke mesh uses reduced-precision positions, which the Vulkan smoke does not convert";
			return false;
		}

		const uint32_t vertexSize = descriptor.GetVertexSize();
		const char* source = static_cast<const char*>(subMesh.m_data);
		vertices.resize(static_cast<size_t>(subMesh.m_vertice_count) * 12);

		for (uint32_t vertex = 0; vertex < subMesh.m_vertice_count; ++vertex)
		{
			const char* input = source + static_cast<size_t>(vertex) * vertexSize;
			float* output = vertices.data() + static_cast<size_t>(vertex) * 12;

			const uint32_t positionOffset = descriptor.GetPositionOffset();
			output[0] = ReadFloat(input, positionOffset + 0);
			output[1] = ReadFloat(input, positionOffset + 4);
			output[2] = ReadFloat(input, positionOffset + 8);

			output[3] = 0.0f;
			output[4] = 0.0f;
			output[5] = 1.0f;
			if (normalIndex >= 0 && Is32BitNormal(descriptor.GetElementFromIndex(normalIndex)))
			{
				const uint32_t normalOffset = descriptor.GetNormalOffset();
				output[3] = ReadFloat(input, normalOffset + 0);
				output[4] = ReadFloat(input, normalOffset + 4);
				output[5] = ReadFloat(input, normalOffset + 8);
			}

			output[6] = 0.0f;
			output[7] = 0.0f;
			if (uvIndex >= 0 && Is32BitUv(descriptor.GetElementFromIndex(uvIndex)))
			{
				const uint32_t uvOffset = descriptor.GetUvOffset();
				output[6] = ReadFloat(input, uvOffset + 0);
				output[7] = ReadFloat(input, uvOffset + 4);
			}

			output[8] = 1.0f;
			output[9] = 1.0f;
			output[10] = 1.0f;
			output[11] = 1.0f;
			if (colorIndex >= 0)
			{
				const VertexElement colorElement = descriptor.GetElementFromIndex(colorIndex);
				const uint32_t colorOffset = descriptor.GetColorOffset();
				if ((colorElement & VertexElement::COLOR_4_FLOATS) == VertexElement::COLOR_4_FLOATS)
				{
					output[8] = ReadFloat(input, colorOffset + 0);
					output[9] = ReadFloat(input, colorOffset + 4);
					output[10] = ReadFloat(input, colorOffset + 8);
					output[11] = ReadFloat(input, colorOffset + 12);
				}
				else if ((colorElement & VertexElement::COLOR_32_BITS_UINT) == VertexElement::COLOR_32_BITS_UINT)
				{
					// Stored as 0xRRGGBBAA.
					const uint32_t packed = ReadUint32(input, colorOffset);
					output[8] = static_cast<float>((packed >> 24) & 0xFF) / 255.0f;
					output[9] = static_cast<float>((packed >> 16) & 0xFF) / 255.0f;
					output[10] = static_cast<float>((packed >> 8) & 0xFF) / 255.0f;
					output[11] = static_cast<float>(packed & 0xFF) / 255.0f;
				}
			}
		}
		return true;
	}

	bool BuildIndices(const MeshData::SubMesh& subMesh, std::vector<uint32_t>& indices)
	{
		if (subMesh.m_index_count == 0)
		{
			indices.resize(subMesh.m_vertice_count);
			for (uint32_t i = 0; i < subMesh.m_vertice_count; ++i)
				indices[i] = i;
			return true;
		}

		indices.resize(subMesh.m_index_count);
		if (subMesh.usesShortIndices)
		{
			const uint16_t* source = static_cast<const uint16_t*>(subMesh.GetIndices());
			if (!source)
				return false;
			for (uint32_t i = 0; i < subMesh.m_index_count; ++i)
				indices[i] = source[i];
		}
		else
		{
			const uint32_t* source = static_cast<const uint32_t*>(subMesh.GetIndices());
			if (!source)
				return false;
			for (uint32_t i = 0; i < subMesh.m_index_count; ++i)
				indices[i] = source[i];
		}
		return true;
	}

	/**
	 * @brief Convert the OpenGL clip-space convention to Vulkan.
	 *
	 * OpenGL has a -1..1 depth range and a y-up NDC; Vulkan uses 0..1 depth and
	 * a y-down NDC. The same engine projection matrix is reused, so both axes
	 * are corrected here.
	 */
	glm::mat4 CreateClipCorrection()
	{
		glm::mat4 correction(1.0f);
		correction[1][1] = -1.0f;
		correction[2][2] = 0.5f;
		correction[3][2] = 0.5f;
		return correction;
	}
}

struct VulkanSceneRenderer::Impl
{
	std::unique_ptr<bones::rhi::Device> device;
	std::unique_ptr<bones::rhi::RenderTarget> target;
	std::unique_ptr<bones::rhi::Shader> vertexShader;
	std::unique_ptr<bones::rhi::Shader> fragmentShader;
	std::unique_ptr<bones::rhi::Pipeline> pipeline;
	std::unique_ptr<bones::rhi::CommandList> commandList;
	std::unique_ptr<bones::rhi::Texture> whiteTexture;
	std::unique_ptr<bones::rhi::Buffer> lightBuffer;
	int width = 0;
	int height = 0;
};

VulkanSceneRenderer::VulkanSceneRenderer() : m_impl(std::make_unique<Impl>())
{
}

VulkanSceneRenderer::~VulkanSceneRenderer() = default;

int VulkanSceneRenderer::GetWidth() const
{
	return m_impl->width;
}

int VulkanSceneRenderer::GetHeight() const
{
	return m_impl->height;
}

bool VulkanSceneRenderer::Initialize(const int width, const int height, std::string& errorOut)
{
	if (width <= 0 || height <= 0)
	{
		errorOut = "Invalid Vulkan smoke resolution";
		return false;
	}

	m_impl->width = width;
	m_impl->height = height;

	m_impl->device = bones::rhi::CreateVulkanDevice();
	if (!m_impl->device)
	{
		errorOut = "Could not create the Vulkan device";
		return false;
	}

	bones::rhi::RenderTargetDesc targetDesc;
	targetDesc.width = static_cast<uint32_t>(width);
	targetDesc.height = static_cast<uint32_t>(height);
	targetDesc.colorFormat = bones::rhi::Format::R8G8B8A8_UNorm;
	targetDesc.depthFormat = bones::rhi::Format::D24_UNorm_S8_UInt;
	targetDesc.debugName = "Vulkan smoke";
	m_impl->target = m_impl->device->CreateRenderTarget(targetDesc);
	if (!m_impl->target || m_impl->target->GetDepthTexture() == nullptr)
	{
		errorOut = "Could not create the Vulkan smoke render target";
		return false;
	}

	bones::rhi::ShaderDesc vertexDesc;
	vertexDesc.stage = bones::rhi::ShaderStage::Vertex;
	vertexDesc.spirv = ShaderVulkanData::standard_vertex;
	vertexDesc.spirvSize = ShaderVulkanData::standard_vertexSize;
	m_impl->vertexShader = m_impl->device->CreateShader(vertexDesc);
	if (!m_impl->vertexShader)
	{
		errorOut = "Could not create the Vulkan standard vertex shader";
		return false;
	}

	bones::rhi::ShaderDesc fragmentDesc;
	fragmentDesc.stage = bones::rhi::ShaderStage::Fragment;
	fragmentDesc.spirv = ShaderVulkanData::standard_fragment;
	fragmentDesc.spirvSize = ShaderVulkanData::standard_fragmentSize;
	m_impl->fragmentShader = m_impl->device->CreateShader(fragmentDesc);
	if (!m_impl->fragmentShader)
	{
		errorOut = "Could not create the Vulkan standard fragment shader";
		return false;
	}

	unsigned char whiteTexture[2 * 2 * 4];
	for (unsigned char& value : whiteTexture)
		value = 255;
	bones::rhi::TextureDesc textureDesc;
	textureDesc.width = 2;
	textureDesc.height = 2;
	textureDesc.format = bones::rhi::Format::R8G8B8A8_UNorm;
	textureDesc.usage = bones::rhi::TextureUsage::Sampled;
	textureDesc.minFilter = bones::rhi::Filter::Nearest;
	textureDesc.magFilter = bones::rhi::Filter::Nearest;
	textureDesc.wrap = bones::rhi::WrapMode::ClampToEdge;
	m_impl->whiteTexture = m_impl->device->CreateTexture(textureDesc, whiteTexture);
	if (!m_impl->whiteTexture)
	{
		errorOut = "Could not create the Vulkan smoke texture";
		return false;
	}

	bones::rhi::BufferDesc lightDesc;
	lightDesc.size = sizeof(LightBlock);
	lightDesc.usage = bones::rhi::BufferUsage::Uniform;
	lightDesc.debugName = "Vulkan smoke LightBlock";
	m_impl->lightBuffer = m_impl->device->CreateBuffer(lightDesc);
	if (!m_impl->lightBuffer)
	{
		errorOut = "Could not create the Vulkan LightBlock buffer";
		return false;
	}

	bones::rhi::PipelineDesc pipelineDesc;
	pipelineDesc.vertexShader = m_impl->vertexShader.get();
	pipelineDesc.fragmentShader = m_impl->fragmentShader.get();
	pipelineDesc.vertexLayout.stride = 12 * sizeof(float);
	pipelineDesc.vertexLayout.attributes = {
		{ 2, bones::rhi::Format::R32G32B32_Float, 0 },
		{ 1, bones::rhi::Format::R32G32B32_Float, 3 * sizeof(float) },
		{ 0, bones::rhi::Format::R32G32_Float, 6 * sizeof(float) },
		{ 3, bones::rhi::Format::R32G32B32A32_Float, 8 * sizeof(float) },
	};
	pipelineDesc.cullMode = bones::rhi::CullMode::None;
	pipelineDesc.depthTest = true;
	pipelineDesc.depthWrite = true;
	pipelineDesc.depthCompare = bones::rhi::CompareOp::LessEqual;
	pipelineDesc.colorFormat = bones::rhi::Format::R8G8B8A8_UNorm;
	pipelineDesc.depthFormat = bones::rhi::Format::D24_UNorm_S8_UInt;
	pipelineDesc.descriptorBindings = {
		{ 0, bones::rhi::DescriptorType::UniformBuffer, bones::rhi::ShaderStageFlags::Fragment },
		{ 1, bones::rhi::DescriptorType::UniformBuffer, bones::rhi::ShaderStageFlags::Vertex | bones::rhi::ShaderStageFlags::Fragment },
		{ 2, bones::rhi::DescriptorType::Texture, bones::rhi::ShaderStageFlags::Fragment },
	};
	m_impl->pipeline = m_impl->device->CreatePipeline(pipelineDesc);
	if (!m_impl->pipeline)
	{
		errorOut = "Could not create the Vulkan smoke pipeline";
		return false;
	}

	m_impl->commandList = m_impl->device->CreateCommandList();
	if (!m_impl->commandList)
	{
		errorOut = "Could not create the Vulkan smoke command list";
		return false;
	}

	return true;
}

bool VulkanSceneRenderer::DrawScene(const std::vector<MeshRenderer*>& meshRenderers, Camera& camera, std::string& errorOut)
{
	if (!m_impl->device || !m_impl->pipeline || !m_impl->commandList)
	{
		errorOut = "The Vulkan scene renderer is not initialized";
		return false;
	}

	glm::vec3 ambient(0.0f);
	for (const Light* light : AssetManager::GetLights())
	{
		if (!light || light->GetType() != LightType::Ambient || !light->IsEnabled())
			continue;
		if (light->GetGameObjectRaw() && !light->GetGameObjectRaw()->IsLocalActive())
			continue;
		const RGBA& color = light->color.GetRGBA();
		ambient += glm::vec3(color.r, color.g, color.b) * light->GetIntensity();
	}

	LightBlock lightBlock;
	int directionalCount = 0;
	for (const Light* light : Graphics::s_directionalLights)
	{
		if (!light || directionalCount >= MAX_LIGHT_COUNT)
			break;
		Vector3 direction(0.0f);
		if (light->GetTransformRaw())
			direction = light->GetTransformRaw()->GetForward();
		direction.x = -direction.x;

		const RGBA& color = light->color.GetRGBA();
		const glm::vec3 finalColor = glm::vec3(color.r, color.g, color.b) * light->GetIntensity();
		lightBlock.directionalLights[directionalCount].direction = glm::vec4(direction.x, direction.y, direction.z, 0.0f);
		lightBlock.directionalLights[directionalCount].color = glm::vec4(finalColor, 0.0f);
		lightBlock.directionalLightIndices[directionalCount] = glm::ivec4(directionalCount, 0, 0, 0);
		directionalCount++;
	}
	lightBlock.usedLightCounts = glm::ivec4(0, 0, directionalCount, 0);
	m_impl->device->UpdateBuffer(*m_impl->lightBuffer, &lightBlock, sizeof(lightBlock));

	struct DrawData
	{
		std::unique_ptr<bones::rhi::Buffer> vertexBuffer;
		std::unique_ptr<bones::rhi::Buffer> indexBuffer;
		std::unique_ptr<bones::rhi::Buffer> frameBuffer;
		uint32_t indexCount = 0;
	};
	// The buffers must outlive the submission, so keep them until WaitIdle.
	std::vector<DrawData> draws;

	for (MeshRenderer* meshRenderer : meshRenderers)
	{
		if (!meshRenderer || !meshRenderer->IsEnabled())
			continue;
		if (meshRenderer->GetGameObjectRaw() && !meshRenderer->GetGameObjectRaw()->IsLocalActive())
			continue;

		const std::shared_ptr<MeshData>& meshData = meshRenderer->GetMeshData();
		if (!meshData)
			continue;
		const std::vector<std::shared_ptr<Material>> materials = meshRenderer->GetMaterials();
		const glm::mat4 model = meshRenderer->GetTransformRaw()->GetTransformationMatrix();
		const glm::mat4 mvp = CreateClipCorrection() * camera.m_viewProjectionMatrix * model;
		const glm::mat4 normalMatrix = glm::mat4(glm::transpose(glm::inverse(glm::mat3(model))));

		for (size_t subMeshIndex = 0; subMeshIndex < meshData->GetSubMeshCount(); ++subMeshIndex)
		{
			const MeshData::SubMesh& subMesh = *meshData->GetSubMesh(subMeshIndex);
			std::vector<float> vertices;
			std::vector<uint32_t> indices;
			if (!BuildCanonicalVertices(subMesh, vertices, errorOut))
				return false;
			if (!BuildIndices(subMesh, indices) || indices.empty())
				continue;

			DrawData draw;
			bones::rhi::BufferDesc vertexBufferDesc;
			vertexBufferDesc.size = vertices.size() * sizeof(float);
			vertexBufferDesc.usage = bones::rhi::BufferUsage::Vertex;
			draw.vertexBuffer = m_impl->device->CreateBuffer(vertexBufferDesc, vertices.data());
			if (!draw.vertexBuffer)
			{
				errorOut = "Could not create the Vulkan scene vertex buffer";
				return false;
			}

			bones::rhi::BufferDesc indexBufferDesc;
			indexBufferDesc.size = indices.size() * sizeof(uint32_t);
			indexBufferDesc.usage = bones::rhi::BufferUsage::Index;
			draw.indexBuffer = m_impl->device->CreateBuffer(indexBufferDesc, indices.data());
			if (!draw.indexBuffer)
			{
				errorOut = "Could not create the Vulkan scene index buffer";
				return false;
			}

			const std::shared_ptr<Material> material = subMeshIndex < materials.size()
				? materials[subMeshIndex]
				: (materials.empty() ? nullptr : materials[0]);
			FrameUniforms frameUniforms;
			frameUniforms.MVP = mvp;
			frameUniforms.model = model;
			frameUniforms.normalMatrix = normalMatrix;
			frameUniforms.ambientLight = glm::vec4(ambient, 0.0f);
			if (material)
			{
				const RGBA& materialColor = material->GetColor().GetRGBA();
				frameUniforms.color = glm::vec4(materialColor.r, materialColor.g, materialColor.b, materialColor.a);
				frameUniforms.tiling = glm::vec2(material->GetTiling().x, material->GetTiling().y);
				frameUniforms.offset = glm::vec2(material->GetOffset().x, material->GetOffset().y);
			}

			bones::rhi::BufferDesc frameBufferDesc;
			frameBufferDesc.size = sizeof(FrameUniforms);
			frameBufferDesc.usage = bones::rhi::BufferUsage::Uniform;
			draw.frameBuffer = m_impl->device->CreateBuffer(frameBufferDesc, &frameUniforms);
			if (!draw.frameBuffer)
			{
				errorOut = "Could not create the Vulkan FrameUniforms buffer";
				return false;
			}

			draw.indexCount = static_cast<uint32_t>(indices.size());
			draws.push_back(std::move(draw));
		}
	}

	if (draws.empty())
	{
		errorOut = "No drawable submesh for the Vulkan scene";
		return false;
	}

	bones::rhi::RenderPassDesc passDesc;
	passDesc.colorTarget = &m_impl->target->GetColorTexture();
	passDesc.depthTarget = m_impl->target->GetDepthTexture();
	passDesc.colorLoadOp = bones::rhi::LoadOp::Clear;
	passDesc.depthLoadOp = bones::rhi::LoadOp::Clear;
	passDesc.depthStoreOp = bones::rhi::StoreOp::Store;
	passDesc.clear.r = 0.0f;
	passDesc.clear.g = 0.0f;
	passDesc.clear.b = 0.0f;
	passDesc.clear.a = 1.0f;
	passDesc.clear.depth = 1.0f;

	m_impl->commandList->Begin();
	m_impl->commandList->BeginRenderPass(passDesc);
	m_impl->commandList->BindPipeline(*m_impl->pipeline);
	m_impl->commandList->BindUniformBuffer(0, *m_impl->lightBuffer);
	m_impl->commandList->BindTexture(2, *m_impl->whiteTexture);
	for (const DrawData& draw : draws)
	{
		m_impl->commandList->BindVertexBuffer(*draw.vertexBuffer);
		m_impl->commandList->BindIndexBuffer(*draw.indexBuffer);
		m_impl->commandList->BindUniformBuffer(1, *draw.frameBuffer);
		m_impl->commandList->DrawIndexed(draw.indexCount);
	}
	m_impl->commandList->EndRenderPass();
	m_impl->commandList->End();

	m_impl->device->Submit(*m_impl->commandList);
	m_impl->device->WaitIdle();
	return true;
}

bool VulkanSceneRenderer::Readback(std::vector<unsigned char>& pixels, std::string& errorOut)
{
	if (!m_impl->device || !m_impl->target)
	{
		errorOut = "The Vulkan smoke renderer is not initialized";
		return false;
	}

	const size_t bytes = static_cast<size_t>(m_impl->width) * m_impl->height * 4;
	pixels.resize(bytes);
	if (!m_impl->device->ReadTexture(m_impl->target->GetColorTexture(), pixels.data(), bytes))
	{
		errorOut = "Could not read the Vulkan smoke render target";
		return false;
	}
	return true;
}

double VulkanSceneRenderer::ComputeCenterLuminance(const std::vector<unsigned char>& pixels, const int width, const int height)
{
	if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * height * 4)
		return 0.0;

	double sumR = 0.0;
	double sumG = 0.0;
	double sumB = 0.0;
	int sampleCount = 0;
	for (int y = height * 45 / 100; y < height * 55 / 100; y += 2)
	{
		for (int x = width * 45 / 100; x < width * 55 / 100; x += 2)
		{
			const size_t sample = (static_cast<size_t>(y) * width + x) * 4;
			sumR += pixels[sample + 0];
			sumG += pixels[sample + 1];
			sumB += pixels[sample + 2];
			sampleCount++;
		}
	}
	if (sampleCount == 0)
		return 0.0;

	const double averageR = sumR / sampleCount;
	const double averageG = sumG / sampleCount;
	const double averageB = sumB / sampleCount;
	return 0.2126 * averageR + 0.7152 * averageG + 0.0722 * averageB;
}

#endif
