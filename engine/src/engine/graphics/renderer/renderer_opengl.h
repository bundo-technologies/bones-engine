// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

/**
 * [Internal]
 */

#if !defined(__PS3__)
#include <engine/api.h>

#include <array>
#include <map>
#include <memory>

#include "renderer.h"
#include <engine/lighting/lighting.h>
#include <engine/graphics/rhi/rhi.h>
#include <engine/graphics/texture/texture.h>

enum class BufferType
{
	Array_Buffer,
	Element_Array_Buffer,
};

enum class BufferMode
{
	Static,
	Dynamic,
};

class API RendererOpengl : public Renderer
{
public:
	RendererOpengl();
	RendererOpengl(const RendererOpengl& other) = delete;
	RendererOpengl& operator=(const RendererOpengl&) = delete;

	[[nodiscard]] GraphicsApi GetGraphicsApi() const override;
	[[nodiscard]] const RendererCapabilities& GetCapabilities() const override;
	[[nodiscard]] bones::rhi::Device* GetRhiDevice() override;

	[[nodiscard]] int Init() override;
	void Setup() override;
	void Stop() override;
	void ResetStateCache() override;
	void NewFrame() override;
	void EndFrame() override;
	void SetViewport(int x, int y, int width, int height) override;
	void SetClearColor(const Color& color) override;
	void SetProjection2D(float projectionSize, float nearClippingPlane, float farClippingPlane) override;
	void SetProjection3D(float fov, float nearClippingPlane, float farClippingPlane, float aspect) override;
	void ResetView() override;
	void SetCameraPosition(const Camera& camera) override;
	void SetCameraPosition(const Vector3& position, const Vector3& rotation) override;
	void ResetTransform() override;
	void SetTransform(const Vector3& position, const Vector3& rotation, const Vector3& scale, bool resetTransform) override;
	void SetTransform(const glm::mat4& mat) override;
	void BindTexture(const Texture& texture) override;
	void DrawSubMesh(const MeshData::SubMesh& subMesh, const Material& material, RenderingSettings& settings) override;
	void DrawSubMesh(const MeshData::SubMesh& subMesh, const Material& material, const Texture& texture, RenderingSettings& settings) override;
	void DrawLine(const Vector3& a, const Vector3& bn, const Color& color, RenderingSettings& settings) override;
	[[nodiscard]] unsigned int CreateNewTexture() override;
	void DeleteTexture(Texture& texture) override;
	void SetTextureData(const Texture& texture, unsigned int textureType, const unsigned char* buffer) override;
	void Clear(ClearMode mode) override;
	void SetFog(bool active) override;
	void SetFogValues(float start, float end, const Color& color) override;

	void DeleteSubMeshData(MeshData::SubMesh& subMesh) override;
	void UploadMeshData(MeshData& meshData) override;

	//Shader
	void UseShaderProgram(unsigned int programId) override;

	void Setlights(const LightsIndices& lightsIndices) override;

#if defined(BONES_RHI_NIM)
	void BeginRenderTarget(bones::rhi::RenderTarget& target) override;
	void EndRenderTarget() override;
	void DrawSubMeshRhi(const MeshData::SubMesh& subMesh, const Material& material, const Texture& texture, const RenderingSettings& settings, uint32_t gpuIndexCount);
	void DrawLineRhi(const Vector3& a, const Vector3& b, const Color& color, RenderingSettings& settings);
	[[nodiscard]] bones::rhi::Pipeline* GetOrCreatePipeline(const bones::rhi::VertexLayout& layout, const RenderingSettings& settings, bones::rhi::Topology topology);
#endif

private:
	void ApplyTextureFilters(const Texture& texture);
	void EnsureLineResources();
	void ReleaseLineResources();
	[[nodiscard]] unsigned int CreateVertexArray();
	void BindVertexArray(unsigned int bufferId);
	void DeleteVertexArray(unsigned int bufferId);

	[[nodiscard]] int GetBufferTypeEnum(BufferType bufferType);
	// int GetBufferModeEnum(BufferMode bufferMode);
	[[nodiscard]] int GetWrapModeEnum(WrapMode wrapMode);
	int maxLightCount = 8;
	void DisableAllLight();
	void SetLight(const int lightIndex, const Light& light, const Vector3& lightPosition, const Vector3& lightDirection) override;

	float fogStart = 0;
	float fogEnd = 10;
	Color fogColor;
	std::array<const Light*, MAX_LIGHT_COUNT> lastUpdatedLights = std::array<const Light*, MAX_LIGHT_COUNT>();
	// int GetCullFaceEnum(CullFace face);
	// float GetAnisotropicValueEnum(Texture::AnisotropicLevel level);

	std::unique_ptr<bones::rhi::Device> m_rhiDevice;

	RenderingSettings lastSettings;
	// Set by ResetStateCache(): the next draw must apply every setting because
	// lastSettings no longer describes the current GL state.
	bool m_forceApplyState = true;
	// A core profile rejects the legacy fixed-function calls with GL_INVALID_ENUM.
	bool m_isCoreProfile = false;
	unsigned int usedTexture = 0;
	unsigned int lastUsedColor = 0x00000000;
	unsigned int lastUsedColor2 = 0xFFFFFFFF;
	unsigned int lastUsedVAO = 0;
	uint64_t lastShaderIdUsedColor = 0;
	unsigned int m_lineProgram = 0;
	unsigned int m_lineVAO = 0;
	unsigned int m_lineVBO = 0;
	int m_lineViewProjLocation = -1;
	int m_lineColorLocation = -1;
	RendererCapabilities m_capabilities;

#if defined(BONES_RHI_NIM)
	std::unique_ptr<bones::rhi::CommandList> m_commandList;
	std::map<std::array<uint32_t, 32>, std::unique_ptr<bones::rhi::Pipeline>> m_pipelineCache;
	std::unique_ptr<bones::rhi::Shader> m_dummyVertexShader;
	std::unique_ptr<bones::rhi::Shader> m_dummyFragmentShader;
	std::unique_ptr<bones::rhi::Buffer> m_lineVertexBuffer;
	bool m_commandListBegun = false;
	bool m_passActive = false;
#endif
	// int GetDrawModeEnum(DrawMode drawMode);
};
#endif