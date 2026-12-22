// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if !defined(__PS3__)
#include "renderer_opengl.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>

#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
#include <glad/gl.h>
#endif

#include <engine/graphics/graphics.h>
#include <engine/graphics/camera.h>
#include <engine/graphics/3d_graphics/mesh_data.h>
#include <engine/graphics/material.h>
#include <engine/graphics/rhi/rhi_opengl.h>

#include <engine/asset_management/asset_manager.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/transform.h>
#include <engine/ui/window.h>
#include <engine/engine.h>

#include <engine/debug/debug.h>
#include <engine/debug/performance.h>
#include <engine/graphics/texture/texture.h>

#include <engine/tools/internal_math.h>
#include <engine/graphics/texture/texture_default.h>
#include <engine/graphics/shader/shader_opengl.h>
#include <engine/graphics/shader/frame_uniforms.h>

namespace
{
	// GL_QUADS does not exist in a core profile: quad submeshes are uploaded as
	// two triangles per quad, so the GPU index count differs from the CPU one.
	uint32_t GetGpuIndexCount(const MeshData::SubMesh& subMesh)
	{
		if (subMesh.m_isQuad && subMesh.m_index_count % 4 == 0)
			return (subMesh.m_index_count / 4) * 6;
		return subMesh.m_index_count;
	}
}

RendererOpengl::RendererOpengl()
{
}

GraphicsApi RendererOpengl::GetGraphicsApi() const
{
	return GraphicsApi::OpenGL;
}

const RendererCapabilities& RendererOpengl::GetCapabilities() const
{
	return m_capabilities;
}

bones::rhi::Device* RendererOpengl::GetRhiDevice()
{
	return m_rhiDevice.get();
}

int RendererOpengl::Init()
{
	lastSettings.useTexture = false;

	int result = 1;
#if defined(_WIN32) || defined(_WIN64) || defined (__LINUX__)
	Window::SetResolution(1280, 720);
#endif

	Debug::Print("-------- OpenGL Renderer initiated --------", true);

	// 0 is used to say "OK"
	if (result == 1)
		result = 0;
	else
		result = -1;

	return result;
}

void RendererOpengl::Setup()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	// The GL context is current here, so create the RHI device once. Resources
	// are being moved onto it while the legacy draw path still uses GL.
	m_rhiDevice = bones::rhi::CreateOpenGLDevice();
	if (!m_rhiDevice)
	{
		Debug::PrintError("[Renderer] Failed to create the OpenGL RHI device", true);
	}
#if defined(BONES_RHI_NIM)
	else
	{
		m_commandList = m_rhiDevice->CreateCommandList();
		if (!m_commandList)
			Debug::PrintError("[Renderer] Failed to create the RHI command list", true);

		// The command-list pipelines only carry the vertex layout and the fixed
		// state; the engine material program stays active for the shader. A
		// trivial program is enough for those pipelines.
		bones::rhi::ShaderDesc dummyVertexDesc;
		dummyVertexDesc.stage = bones::rhi::ShaderStage::Vertex;
		dummyVertexDesc.glslSource = "#version 330 core\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
		m_dummyVertexShader = m_rhiDevice->CreateShader(dummyVertexDesc);
		bones::rhi::ShaderDesc dummyFragmentDesc;
		dummyFragmentDesc.stage = bones::rhi::ShaderStage::Fragment;
		dummyFragmentDesc.glslSource = "#version 330 core\nout vec4 o_color;\nvoid main() { o_color = vec4(1.0); }\n";
		m_dummyFragmentShader = m_rhiDevice->CreateShader(dummyFragmentDesc);
		if (!m_dummyVertexShader || !m_dummyFragmentShader)
			Debug::PrintError("[Renderer] Failed to create the RHI placeholder shaders", true);

		bones::rhi::BufferDesc lineBufferDesc;
		lineBufferDesc.size = 6 * sizeof(float);
		lineBufferDesc.usage = bones::rhi::BufferUsage::Vertex;
		m_lineVertexBuffer = m_rhiDevice->CreateBuffer(lineBufferDesc);
		if (!m_lineVertexBuffer)
			Debug::PrintError("[Renderer] Failed to create the RHI line vertex buffer", true);
	}
#endif

	// Query the device once.
	m_capabilities.api = GraphicsApi::OpenGL;
	m_capabilities.apiName = "OpenGL";
	const char* glVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	const char* glRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
	if (glVersion)
		m_capabilities.apiVersion = glVersion;
	if (glRenderer)
		m_capabilities.deviceName = glRenderer;
	GLint maxTextureSize = 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
	m_capabilities.maxTextureSize = static_cast<int>(maxTextureSize);

	int major = 0;
	int minor = 0;
	if (glVersion)
		std::sscanf(glVersion, "%d.%d", &major, &minor);
	m_capabilities.supportsInstancing = major > 3 || (major == 3 && minor >= 3);
	m_capabilities.supportsGeometryShaders = major > 3 || (major == 3 && minor >= 2);
	m_capabilities.supportsCompute = major > 4 || (major == 4 && minor >= 3);

	Debug::Print("[Renderer] " + m_capabilities.apiName + " | " + m_capabilities.deviceName + " | " + m_capabilities.apiVersion
		+ " | max texture: " + std::to_string(m_capabilities.maxTextureSize), true);

	// The legacy fixed-function entry points below only exist in a
	// compatibility profile. In a core profile they raise GL_INVALID_ENUM
	// (1280) and change nothing, so skip them there.
	GLint profileMask = 0;
	glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profileMask);
	m_isCoreProfile = (profileMask & GL_CONTEXT_CORE_PROFILE_BIT) != 0;

	// TODO: this part needs to be improved
	if (!m_isCoreProfile)
	{
		glEnable(GL_NORMALIZE);
		glEnable(GL_TEXTURE_2D);
		glDisable(GL_ALPHA_TEST);
		glEnable(GL_COLOR_MATERIAL);
		glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	}

	glDepthFunc(GL_LESS);
	glEnable(GL_CULL_FACE);
	glFrontFace(GL_CCW);
	glEnable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);

#if defined(_WIN32) || defined(_WIN64) || defined (__LINUX__)
	glEnable(GL_MULTISAMPLE);
#endif

	// Disable ambient light
	if (!m_isCoreProfile)
	{
		GLfloat globalAmbient[] = { 0.0f, 0.0f, 0.0f, 1.0f };
		glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmbient);
	}

	lastSettings.invertFaces = false;
	lastSettings.renderingMode = MaterialRenderingMode::Opaque;
	lastSettings.useDepth = true;
	lastSettings.useLighting = false;
	lastSettings.useTexture = true;
	lastSettings.max_depth = false;
}

void RendererOpengl::Stop()
{
#if defined(BONES_RHI_NIM)
	m_passActive = false;
	m_commandListBegun = false;
	m_pipelineCache.clear();
	m_dummyVertexShader.reset();
	m_dummyFragmentShader.reset();
	m_lineVertexBuffer.reset();
	m_commandList.reset();
#endif
	ReleaseLineResources();
	m_rhiDevice.reset();
}

void RendererOpengl::EnsureLineResources()
{
	if (m_lineProgram != 0)
	{
		return;
	}

	static const char* blockSource =
		"layout(std140) uniform FrameUniforms\n"
		"{\n"
		"\tmat4 MVP;\n"
		"\tmat4 model;\n"
		"\tmat4 normalMatrix;\n"
		"\tvec4 color;\n"
		"\tvec2 tiling;\n"
		"\tvec2 offset;\n"
		"\tvec3 ambientLight;\n"
		"};\n";

	static const std::string vertexSource =
		std::string("#version 330 core\n")
		+ "layout(location = 0) in vec3 a_position;\n"
		+ blockSource
		+ "void main() { gl_Position = MVP * vec4(a_position, 1.0); }\n";

	static const std::string fragmentSource =
		std::string("#version 330 core\n")
		+ blockSource
		+ "out vec4 o_color;\n"
		+ "void main() { o_color = color; }\n";

	auto compile = [](GLenum type, const char* source) -> unsigned int
	{
		const GLuint shader = glCreateShader(type);
		glShaderSource(shader, 1, &source, nullptr);
		glCompileShader(shader);
		GLint status = 0;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
		if (status == GL_FALSE)
		{
			char log[512] = {};
			glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
			Debug::PrintError(std::string("[Renderer] Line shader compile error: ") + log, true);
			glDeleteShader(shader);
			return 0;
		}
		return shader;
	};

	const unsigned int vertexShader = compile(GL_VERTEX_SHADER, vertexSource.c_str());
	const unsigned int fragmentShader = compile(GL_FRAGMENT_SHADER, fragmentSource.c_str());
	if (vertexShader == 0 || fragmentShader == 0)
	{
		if (vertexShader)
			glDeleteShader(vertexShader);
		if (fragmentShader)
			glDeleteShader(fragmentShader);
		return;
	}

	m_lineProgram = glCreateProgram();
	glAttachShader(m_lineProgram, vertexShader);
	glAttachShader(m_lineProgram, fragmentShader);
	glLinkProgram(m_lineProgram);
	glDeleteShader(vertexShader);
	glDeleteShader(fragmentShader);

	GLint linked = 0;
	glGetProgramiv(m_lineProgram, GL_LINK_STATUS, &linked);
	if (linked == GL_FALSE)
	{
		char log[512] = {};
		glGetProgramInfoLog(m_lineProgram, sizeof(log), nullptr, log);
		Debug::PrintError(std::string("[Renderer] Line shader link error: ") + log, true);
		glDeleteProgram(m_lineProgram);
		m_lineProgram = 0;
		return;
	}

	// The line program reads the same FrameUniforms block as the mesh shaders,
	// bound at point 1 by the command list.
	const GLuint frameBlockIndex = glGetUniformBlockIndex(m_lineProgram, "FrameUniforms");
	if (frameBlockIndex != GL_INVALID_INDEX)
	{
		glUniformBlockBinding(m_lineProgram, frameBlockIndex, 1);
	}

	glGenVertexArrays(1, &m_lineVAO);
	glGenBuffers(1, &m_lineVBO);
	glBindVertexArray(m_lineVAO);
	glBindBuffer(GL_ARRAY_BUFFER, m_lineVBO);
	glBufferData(GL_ARRAY_BUFFER, 6 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
	glBindVertexArray(0);
	lastUsedVAO = 0;
}

void RendererOpengl::ReleaseLineResources()
{
	if (m_lineVBO != 0)
	{
		glDeleteBuffers(1, &m_lineVBO);
		m_lineVBO = 0;
	}
	if (m_lineVAO != 0)
	{
		glDeleteVertexArrays(1, &m_lineVAO);
		m_lineVAO = 0;
	}
	if (m_lineProgram != 0)
	{
		glDeleteProgram(m_lineProgram);
		m_lineProgram = 0;
	}
	m_lineViewProjLocation = -1;
	m_lineColorLocation = -1;
}

void RendererOpengl::ResetStateCache()
{
	// The GL state may have been changed behind our back (Qt paints in the
	// same context). Forget every cached value and force the next draw to
	// apply all the settings instead of trusting lastSettings.
	m_forceApplyState = true;
	lastSettings = RenderingSettings();
	usedTexture = 0;
	lastUsedColor = 0x00000000;
	lastUsedColor2 = 0xFFFFFFFF;
	lastUsedVAO = 0;
	lastShaderIdUsedColor = 0;

	// These caches live in Graphics and are shared with the legacy draw path.
	Graphics::s_currentShader = nullptr;
	Graphics::s_currentMaterial = nullptr;
}

void RendererOpengl::NewFrame()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	lastUsedColor = 0x00000000;
	lastUsedColor2 = 0xFFFFFFFF;

	for (int i = 0; i < maxLightCount; i++)
	{
		lastUpdatedLights[i] = nullptr;
	}
	lastUsedVAO = -1;
}

void RendererOpengl::EndFrame()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	SCOPED_PROFILER("RendererOpengl::EndFrame", scopeBenchmark);

#if defined(BONES_RHI_NIM)
	if (m_commandListBegun && m_commandList)
	{
		m_commandList->End();
		m_commandListBegun = false;
	}
#endif

	usedTexture = 0;
}

void RendererOpengl::SetViewport(int x, int y, int width, int height)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	glViewport(x, y, width, height);
}

#if defined(BONES_RHI_NIM)
void RendererOpengl::BeginRenderTarget(bones::rhi::RenderTarget& target)
{
	if (!m_commandList)
		return;

	if (!m_commandListBegun)
	{
		m_commandList->Begin();
		m_commandListBegun = true;
	}

	// The engine clears the target itself (sky colour + depth) right after
	// binding it, so the pass only loads the existing contents.
	bones::rhi::RenderPassDesc desc;
	desc.colorTarget = &target.GetColorTexture();
	desc.depthTarget = target.GetDepthTexture();
	desc.colorLoadOp = bones::rhi::LoadOp::Load;
	desc.depthLoadOp = bones::rhi::LoadOp::Load;
	m_commandList->BeginRenderPass(desc);
	m_passActive = true;
}

void RendererOpengl::EndRenderTarget()
{
	if (!m_passActive || !m_commandList)
		return;

	m_commandList->EndRenderPass();
	m_passActive = false;
}
#endif

void RendererOpengl::SetClearColor(const Color& color)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	const RGBA& rgba = color.GetRGBA();
	glClearColor(rgba.r, rgba.g, rgba.b, rgba.a);
}

void RendererOpengl::SetProjection2D(float projectionSize, float nearClippingPlane, float farClippingPlane)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	const float halfRatio = Graphics::usedCamera->GetAspectRatio() / 2.0f * 10 * (projectionSize / 5.0f);
	const float halfOne = 0.5f * 10 * (projectionSize / 5.0f);
	glOrtho(-halfRatio, halfRatio, -halfOne, halfOne, nearClippingPlane, farClippingPlane);
}

void RendererOpengl::SetProjection3D(float fov, float nearClippingPlane, float farClippingPlane, float aspect)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
#if defined(_WIN32) || defined(_WIN64) || defined (__LINUX__)
	const GLfloat zNear = nearClippingPlane;
	const GLfloat zFar = farClippingPlane;
	const GLfloat fH = tan(fov / 360.0f * 3.14159f) * zNear;
	const GLfloat fW = fH * aspect;
	glFrustum(-fW, fW, -fH, fH, zNear, zFar);
#endif
}

void RendererOpengl::ResetView()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glRotatef(180, 0, 1, 0);
}

void RendererOpengl::SetCameraPosition(const Camera& camera)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glMultMatrixf((float*)&camera.m_cameraTransformMatrix);
}

void RendererOpengl::SetCameraPosition(const Vector3& position, const Vector3& rotation)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glRotatef(-rotation.z, 0, 0, 1);
	glRotatef(rotation.x, 1, 0, 0);
	glRotatef(rotation.y + 180, 0, 1, 0);
	glTranslatef(position.x, -position.y, -position.z);
}

void RendererOpengl::ResetTransform()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

void RendererOpengl::SetTransform(const Vector3& position, const Vector3& rotation, const Vector3& scale, bool resetTransform)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glTranslatef(-position.x, position.y, position.z);

	glRotatef(-rotation.y, 0, 1, 0);
	glRotatef(rotation.x, 1, 0, 0);
	glRotatef(-rotation.z, 0, 0, 1);

	glScalef(scale.x, scale.y, scale.z);
}

void RendererOpengl::SetTransform(const glm::mat4& mat)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	glMatrixMode(GL_MODELVIEW);
	glMultMatrixf((float*)&mat);
}

void RendererOpengl::BindTexture(const Texture& texture)
{
	// Should be deleted?

	/*glBindTexture(GL_TEXTURE_2D, texture.GetTextureId());
	ApplyTextureFilters(texture);*/
	//float borderColor[] = { 1.0f, 1.0f, 1.0f, 0.0f };
	//glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
}

void RendererOpengl::ApplyTextureFilters(const Texture& texture)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	// Get the right filter depending of the texture settings
	int minFilterValue = GL_LINEAR;
	int magfilterValue = GL_LINEAR;
	if (texture.GetFilter() == Filter::Bilinear)
	{
		if (texture.GetUseMipmap())
		{
			minFilterValue = GL_LINEAR_MIPMAP_LINEAR;
		}
		else
		{
			minFilterValue = GL_LINEAR;
		}
		magfilterValue = GL_LINEAR;
	}
	else if (texture.GetFilter() == Filter::Point)
	{
		if (texture.GetUseMipmap())
		{
			minFilterValue = GL_NEAREST_MIPMAP_NEAREST;
		}
		else
		{
			minFilterValue = GL_NEAREST;
		}
		magfilterValue = GL_NEAREST;
	}
	const int wrap = GetWrapModeEnum(texture.GetWrapMode());

	// Apply filters

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilterValue);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magfilterValue);
}

void RendererOpengl::DrawSubMesh(const MeshData::SubMesh& subMesh, const Material& material, RenderingSettings& settings)
{
	DrawSubMesh(subMesh, material, *material.GetTexture(), settings);
}

void RendererOpengl::DrawSubMesh(const MeshData::SubMesh& subMesh, const Material& material, const Texture& texture, RenderingSettings& settings)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	// After ResetStateCache() the cached settings no longer describe the GL
	// state, so apply every setting once.
	const bool force = m_forceApplyState;

	// Apply rendering settings
	if (force || lastSettings.invertFaces != settings.invertFaces)
	{
		if (settings.invertFaces)
		{
			glFrontFace(GL_CW);
		}
		else
		{
			glFrontFace(GL_CCW);
		}
	}

	if (force || lastSettings.useDepth != settings.useDepth)
	{
		if (settings.useDepth)
		{
			glEnable(GL_DEPTH_TEST);
		}
		else
		{
			glDisable(GL_DEPTH_TEST);
		}
	}

	if (force || lastSettings.renderingMode != settings.renderingMode)
	{
		if (settings.renderingMode == MaterialRenderingMode::Opaque)
		{
			glDisable(GL_BLEND);
			if (!m_isCoreProfile)
				glDisable(GL_ALPHA_TEST);
		}
		else if (settings.renderingMode == MaterialRenderingMode::Cutout)
		{
			glDisable(GL_BLEND);
			// GL_ALPHA_TEST is not available in a core profile: the material
			// shader has to discard the transparent fragments instead.
			if (!m_isCoreProfile)
			{
				glEnable(GL_ALPHA_TEST);
				glAlphaFunc(GL_GEQUAL, material.GetAlphaCutoff());
			}
		}
		else
		{
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			if (!m_isCoreProfile)
				glDisable(GL_ALPHA_TEST);
		}
	}

	if (force || lastSettings.useLighting != settings.useLighting)
	{
		if (!m_isCoreProfile)
		{
			if (settings.useLighting)
				glEnable(GL_LIGHTING);
			else
				glDisable(GL_LIGHTING);
		}
	}

	if (force || lastSettings.useTexture != settings.useTexture)
	{
		if (!m_isCoreProfile)
		{
			if (settings.useTexture)
				glEnable(GL_TEXTURE_2D);
			else
				glDisable(GL_TEXTURE_2D);
		}
	}

	if (settings.renderingMode == MaterialRenderingMode::Transparent || settings.max_depth)
	{
		glDepthMask(GL_FALSE);
	}

	if (force || lastSettings.max_depth != settings.max_depth)
	{
		if (settings.max_depth)
		{
			glDepthRange(0.9999f, 1);
		}
		else
		{
			glDepthRange(0, 1);
		}
	}

	if (force || lastSettings.wireframe != settings.wireframe)
	{
		if (settings.wireframe)
		{
			glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
		}
		else
		{
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		}
	}

	// Keep in memory the used settings
	lastSettings.invertFaces = settings.invertFaces;
	lastSettings.renderingMode = settings.renderingMode;
	lastSettings.useDepth = settings.useDepth;
	lastSettings.useLighting = settings.useLighting;
	lastSettings.useTexture = settings.useTexture;
	lastSettings.max_depth = settings.max_depth;
	lastSettings.wireframe = settings.wireframe;

	// Maybe check if useLighting was changed to recalculate the color in fixed pipeline?
	if (force || lastUsedColor != material.GetColor().GetUnsignedIntRGBA() ||
		lastUsedColor2 != subMesh.m_meshData->unifiedColor.GetUnsignedIntRGBA() ||
		(!s_UseOpenGLFixedFunctions && lastShaderIdUsedColor != material.GetShader()->m_fileId))
	{
		lastUsedColor = material.GetColor().GetUnsignedIntRGBA();
		lastUsedColor2 = subMesh.m_meshData->unifiedColor.GetUnsignedIntRGBA();
		const Vector4 colorMix = (material.GetColor() * subMesh.m_meshData->unifiedColor).GetRGBA().ToVector4();
		if constexpr (s_UseOpenGLFixedFunctions)
		{
			if (settings.useLighting)
			{
				GLfloat materialDiffuse[] = { colorMix.x, colorMix.y, colorMix.z, colorMix.w };
				//glMaterialfv(GL_FRONT, GL_DIFFUSE, materialDiffuse);
			}
			else
			{
				//glColor4f(colorMix.x, colorMix.y, colorMix.z, colorMix.w);
			}
		}
		else
		{
			lastShaderIdUsedColor = material.GetShader()->m_fileId;
			material.GetShader()->SetShaderAttribut("color", colorMix);
		}
	}

	// Fix for wireframe using the fixed pipeline
#if defined(EDITOR)
	if constexpr (s_UseOpenGLFixedFunctions)
	{
		if (settings.wireframe)
		{
			const Vector4 colorMix = (material.GetColor() * subMesh.m_meshData->unifiedColor).GetRGBA().ToVector4();
			glColor4f(colorMix.x, colorMix.y, colorMix.z, colorMix.w);
		}
		else 
		{
			glColor4f(1, 1, 1, 1);
		}
	}
#endif

	// Draw. GL_QUADS does not exist in a core profile, so indexed quad
	// submeshes are uploaded as two triangles per quad (see UploadMeshData).
	const uint32_t gpuIndexCount = GetGpuIndexCount(subMesh);
#if defined(BONES_RHI_NIM)
	DrawSubMeshRhi(subMesh, material, texture, settings, gpuIndexCount);
#else
	//Bind all the data
	if (lastUsedVAO != subMesh.VAO)
	{
		glBindVertexArray(subMesh.VAO);
		lastUsedVAO = subMesh.VAO;
	}
	const TextureDefault& openglTexture = dynamic_cast<const TextureDefault&>(texture);
	if (usedTexture != openglTexture.GetTextureId())
	{
		usedTexture = openglTexture.GetTextureId();
		texture.Bind();
	}

	if constexpr (s_UseOpenGLFixedFunctions)
	{
		glMatrixMode(GL_TEXTURE);
		glLoadIdentity();
		glTranslatef(material.GetOffset().x, material.GetOffset().y, 0);
		glScalef(material.GetTiling().x, material.GetTiling().y, 1.0f);
	}
	else
	{
		// The legacy backend keeps the engine program; its FrameUniforms
		// block is fed by the shared UBO.
		if (ShaderOpenGL* shader = dynamic_cast<ShaderOpenGL*>(material.GetShader().get()))
			shader->BindFrameUniformsLegacy();
	}

	if (subMesh.m_index_count == 0)
	{
		// Without indices there is nothing to expand; a single quad can still
		// be drawn as a triangle fan, which is valid in a core profile.
		const int primitiveType = (subMesh.m_isQuad && subMesh.m_vertice_count == 4) ? GL_TRIANGLE_FAN : GL_TRIANGLES;
		glDrawArrays(primitiveType, 0, subMesh.m_vertice_count);
	}
	else
	{
		// UploadMeshData widens 16-bit CPU indices to the RHI's 32-bit format.
		glDrawElements(GL_TRIANGLES, gpuIndexCount, GL_UNSIGNED_INT, 0);
	}
#endif

#if defined(EDITOR)
	if (Graphics::usedCamera->IsEditor())
	{
		if (subMesh.m_index_count == 0)
		{
			Performance::AddDrawTriangles((subMesh.m_isQuad && subMesh.m_vertice_count == 4) ? 2 : subMesh.m_vertice_count / 3);
		}
		else
		{
			Performance::AddDrawTriangles(gpuIndexCount / 3);
		}
		Performance::AddDrawCall();
	}
#endif

	glDepthMask(GL_TRUE);
	m_forceApplyState = false;
}

#if defined(BONES_RHI_NIM)
bones::rhi::Pipeline* RendererOpengl::GetOrCreatePipeline(const bones::rhi::VertexLayout& layout, const RenderingSettings& settings, const bones::rhi::Topology topology)
{
	const bool blend = settings.renderingMode == MaterialRenderingMode::Transparent;
	const bool depthWrite = !(settings.renderingMode == MaterialRenderingMode::Transparent || settings.max_depth);

	std::array<uint32_t, 32> key{};
	key[0] = static_cast<uint32_t>(topology);
	key[1] = static_cast<uint32_t>(bones::rhi::CullMode::Back);
	key[2] = static_cast<uint32_t>(settings.invertFaces ? bones::rhi::FrontFace::Clockwise : bones::rhi::FrontFace::CounterClockwise);
	key[3] = settings.useDepth ? 1 : 0;
	key[4] = depthWrite ? 1 : 0;
	key[5] = blend ? 1 : 0;
	key[6] = layout.stride;
	key[7] = static_cast<uint32_t>(layout.attributes.size());
	for (size_t i = 0; i < layout.attributes.size() && i < 8; i++)
	{
		key[8 + i * 3 + 0] = layout.attributes[i].location;
		key[8 + i * 3 + 1] = static_cast<uint32_t>(layout.attributes[i].format);
		key[8 + i * 3 + 2] = layout.attributes[i].offset;
	}

	const auto existing = m_pipelineCache.find(key);
	if (existing != m_pipelineCache.end())
		return existing->second.get();

	if (!m_rhiDevice || !m_dummyVertexShader || !m_dummyFragmentShader)
		return nullptr;

	bones::rhi::PipelineDesc desc;
	desc.vertexShader = m_dummyVertexShader.get();
	desc.fragmentShader = m_dummyFragmentShader.get();
	desc.vertexLayout = layout;
	desc.topology = topology;
	desc.cullMode = bones::rhi::CullMode::Back;
	desc.frontFace = settings.invertFaces ? bones::rhi::FrontFace::Clockwise : bones::rhi::FrontFace::CounterClockwise;
	desc.depthTest = settings.useDepth;
	desc.depthWrite = depthWrite;
	desc.depthCompare = bones::rhi::CompareOp::Less;
	desc.blendMode = blend ? bones::rhi::BlendMode::AlphaBlend : bones::rhi::BlendMode::Opaque;
	desc.colorFormat = bones::rhi::Format::R8G8B8A8_UNorm;
	desc.depthFormat = bones::rhi::Format::D24_UNorm_S8_UInt;

	std::unique_ptr<bones::rhi::Pipeline> pipeline = m_rhiDevice->CreatePipeline(desc);
	if (!pipeline)
	{
		Debug::PrintError("[Renderer] Failed to create the RHI pipeline", true);
		return nullptr;
	}

	auto& slot = m_pipelineCache[key];
	slot = std::move(pipeline);
	return slot.get();
}

void RendererOpengl::DrawLineRhi(const Vector3& a, const Vector3& b, const Color& color, RenderingSettings& settings)
{
	if (!m_passActive || !m_commandList || !m_rhiDevice || !Graphics::usedCamera)
		return;

	EnsureLineResources();
	if (m_lineProgram == 0 || !m_lineVertexBuffer)
		return;

	const float vertices[6] = { a.x, a.y, a.z, b.x, b.y, b.z };
	m_rhiDevice->UpdateBuffer(*m_lineVertexBuffer, vertices, sizeof(vertices));

	RenderingSettings lineSettings = settings;
	lineSettings.renderingMode = MaterialRenderingMode::Transparent;
	lineSettings.useLighting = false;
	lineSettings.useTexture = false;

	bones::rhi::VertexLayout layout;
	layout.stride = 3 * sizeof(float);
	layout.attributes.push_back({ 0, bones::rhi::Format::R32G32B32_Float, 0 });

	bones::rhi::Pipeline* pipeline = GetOrCreatePipeline(layout, lineSettings, bones::rhi::Topology::LineList);
	if (!pipeline)
		return;

	const RenderingSettings previousSettings = lastSettings;
	glDepthRange(0, 1);

	m_commandList->BindPipeline(*pipeline);
	m_commandList->BindVertexBuffer(*m_lineVertexBuffer);

	// The line program is engine-owned: bind it after the pipeline, which
	// only provided the geometry layout and the fixed state. Its uniforms
	// come from the shared FrameUniforms block.
	glUseProgram(m_lineProgram);

	FrameUniforms lineUniforms;
	lineUniforms.MVP = Graphics::usedCamera->m_viewProjectionMatrix;
	const RGBA& vec4Color = color.GetRGBA();
	lineUniforms.color = glm::vec4(vec4Color.r, vec4Color.g, vec4Color.b, vec4Color.a);
	ShaderOpenGL::BindFrameUniforms(*m_commandList, lineUniforms);

	m_commandList->Draw(2);

	glDepthRange(previousSettings.max_depth ? 0.9999f : 0.0f, 1.0f);
	lastSettings = previousSettings;

	// The line program is bound now: make the next material re-bind its own.
	Graphics::s_currentShader = nullptr;
	Graphics::s_currentMaterial = nullptr;
}

void RendererOpengl::DrawSubMeshRhi(const MeshData::SubMesh& subMesh, const Material& material, const Texture& texture, const RenderingSettings& settings, const uint32_t gpuIndexCount)
{
	if (!m_passActive || !m_commandList || !m_rhiDevice)
		return;

	// A single quad without indices cannot be expressed with the core topology
	// enum (it has no triangle fan): keep the legacy draw for that case.
	if (subMesh.m_index_count == 0 && subMesh.m_isQuad && subMesh.m_vertice_count == 4)
	{
		glDrawArrays(GL_TRIANGLE_FAN, 0, subMesh.m_vertice_count);
		return;
	}

	GLint engineProgram = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &engineProgram);

	const VertexDescriptor& descriptor = subMesh.m_vertexDescriptor;
	bones::rhi::VertexLayout layout;
	layout.stride = descriptor.GetVertexSize();
	if (descriptor.GetUvIndex() != uint32_t(-1))
		layout.attributes.push_back({ 0, bones::rhi::Format::R32G32_Float, descriptor.GetUvOffset() });
	if (descriptor.GetNormalIndex() != uint32_t(-1))
		layout.attributes.push_back({ 1, bones::rhi::Format::R32G32B32_Float, descriptor.GetNormalOffset() });
	if (descriptor.GetPositionIndex() != uint32_t(-1))
		layout.attributes.push_back({ 2, bones::rhi::Format::R32G32B32_Float, descriptor.GetPositionOffset() });
	if (descriptor.GetColorIndex() != uint32_t(-1))
		layout.attributes.push_back({ 3, bones::rhi::Format::R32G32B32A32_Float, descriptor.GetColorOffset() });

	bones::rhi::Pipeline* pipeline = GetOrCreatePipeline(layout, settings, bones::rhi::Topology::TriangleList);
	if (!pipeline)
		return;

	m_commandList->BindPipeline(*pipeline);

	// All per-draw and per-material values travel in the shared std140 block.
	if (ShaderOpenGL* shader = dynamic_cast<ShaderOpenGL*>(material.GetShader().get()))
		shader->BindFrameUniforms(*m_commandList);

	if (subMesh.m_vertexBuffer)
		m_commandList->BindVertexBuffer(*subMesh.m_vertexBuffer);
	if (subMesh.m_index_count > 0 && subMesh.m_indexBuffer)
		m_commandList->BindIndexBuffer(*subMesh.m_indexBuffer);

	const TextureDefault& engineTexture = dynamic_cast<const TextureDefault&>(texture);
	if (bones::rhi::Texture* rhiTexture = engineTexture.GetRhiTexture())
		m_commandList->BindTexture(0, *rhiTexture);

	// The pipeline carries the layout and the fixed state; the engine material
	// program stays responsible for the shader and its uniforms.
	glUseProgram(static_cast<GLuint>(engineProgram));

	if (subMesh.m_index_count == 0)
		m_commandList->Draw(subMesh.m_vertice_count);
	else
		m_commandList->DrawIndexed(gpuIndexCount);
}
#endif

// TODO : Improve this function, it's not optimized and not using shaders
void RendererOpengl::DrawLine(const Vector3& a, const Vector3& b, const Color& color, RenderingSettings& settings)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

#if defined(BONES_RHI_NIM)
	DrawLineRhi(a, b, color, settings);
#else
	if constexpr (!s_UseOpenGLFixedFunctions)
	{
		if (!Graphics::usedCamera)
		{
			return;
		}

		EnsureLineResources();
		if (m_lineProgram == 0)
		{
			return;
		}

		// Save the cached state this function overrides so the next legacy
		// draw starts from a consistent cache again.
		const RenderingSettings previousSettings = lastSettings;

		if (settings.useDepth)
			glEnable(GL_DEPTH_TEST);
		else
			glDisable(GL_DEPTH_TEST);

		glDepthMask(GL_TRUE);
		glDepthRange(0, 1);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

		glUseProgram(m_lineProgram);

		FrameUniforms lineUniforms;
		lineUniforms.MVP = Graphics::usedCamera->m_viewProjectionMatrix;
		const RGBA& vec4Color = color.GetRGBA();
		lineUniforms.color = glm::vec4(vec4Color.r, vec4Color.g, vec4Color.b, vec4Color.a);
		ShaderOpenGL::BindFrameUniformsLegacy(lineUniforms);

		const float vertices[6] = { a.x, a.y, a.z, b.x, b.y, b.z };
		glBindVertexArray(m_lineVAO);
		glBindBuffer(GL_ARRAY_BUFFER, m_lineVBO);
		glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
		glDrawArrays(GL_LINES, 0, 2);
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glUseProgram(0);

		// Restore the GL state the previous draw left behind. The program and
		// VAO caches are invalidated instead of restored: the next draw always
		// binds its own program and VAO.
		if (previousSettings.useDepth)
			glEnable(GL_DEPTH_TEST);
		else
			glDisable(GL_DEPTH_TEST);
		if (previousSettings.renderingMode == MaterialRenderingMode::Transparent)
			glEnable(GL_BLEND);
		else
			glDisable(GL_BLEND);
		glDepthRange(previousSettings.max_depth ? 0.9999f : 0.0f, 1.0f);
		glDepthMask(GL_TRUE);

		lastSettings = previousSettings;
		lastUsedVAO = 0;
		Graphics::s_currentShader = nullptr;
		Graphics::s_currentMaterial = nullptr;
		return;
	}

	if (settings.useDepth)
		glEnable(GL_DEPTH_TEST);
	else
		glDisable(GL_DEPTH_TEST);

	if (lastUsedVAO != 0)
	{
		glBindVertexArray(0);
		lastUsedVAO = 0;
	}
	glDepthRange(0, 1);
	glEnable(GL_BLEND);
	glDisable(GL_ALPHA_TEST);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDisable(GL_LIGHTING);
	glDisable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
	glEnableClientState(GL_VERTEX_ARRAY);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_NORMAL_ARRAY);

	glDisableVertexAttribArray(0);
	glDisableVertexAttribArray(1);
	glDisableVertexAttribArray(2);

	lastSettings.renderingMode = MaterialRenderingMode::Transparent;
	lastSettings.useDepth = settings.useDepth;
	lastSettings.useLighting = false;
	lastSettings.useTexture = false;
	usedTexture = 0;

	struct Vertex
	{
		float x, y, z;
	};

	Vertex ver[2];
	ver[0].x = a.x;
	ver[0].y = a.y;
	ver[0].z = a.z;

	ver[1].x = b.x;
	ver[1].y = b.y;
	ver[1].z = b.z;
	static const int stride = sizeof(Vertex);
	glVertexPointer(3, GL_FLOAT, stride, &ver[0].x);

	const RGBA& vec4Color = color.GetRGBA();
	glColor4f(vec4Color.r, vec4Color.g, vec4Color.b, vec4Color.a);
	lastUsedColor = 0x00000000;
	lastUsedColor2 = 0xFFFFFFFF;
	glDrawArrays(GL_LINES, 0, 2);
	glColor4f(1, 1, 1, 1);
#endif
}

unsigned int RendererOpengl::CreateNewTexture()
{
	// Should be deleted
	unsigned int textureId = 0;
	return textureId;
}

void RendererOpengl::DeleteTexture(Texture& texture)
{
	// Should be deleted
}

void RendererOpengl::SetTextureData(const Texture& texture, unsigned int textureType, const unsigned char* buffer)
{
	// Should be deleted
}

void RendererOpengl::SetLight(const int lightIndex, const Light& light, const Vector3& lightPosition, const Vector3& lightDirection)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (lightIndex >= maxLightCount)
	{
		return;
	}

	float intensity = light.m_intensity;
	const Color& color = light.color;
	const LightType& type = light.m_type;

	glEnable(GL_LIGHT0 + lightIndex);

	// Do not reupdate values if this light has been already updated in the same frame
	if (lastUpdatedLights[lightIndex] == &light)
	{
		return;
	}

	lastUpdatedLights[lightIndex] = &light;

	float lightAttenuation[1] = { light.GetQuadraticValue() };
	float lightLinearAttenuation[1] = { light.GetLinearValue() };
	float lightConstAttenuation[1] = { 1 };
	if (type == LightType::Directional || type == LightType::Ambient)
	{
		lightAttenuation[0] = { 0 };
		lightLinearAttenuation[0] = { 0 };
		lightConstAttenuation[0] = { 1 };
	}

	glLightfv(GL_LIGHT0 + lightIndex, GL_QUADRATIC_ATTENUATION, lightAttenuation);
	glLightfv(GL_LIGHT0 + lightIndex, GL_LINEAR_ATTENUATION, lightLinearAttenuation);
	glLightfv(GL_LIGHT0 + lightIndex, GL_CONSTANT_ATTENUATION, lightConstAttenuation);

	// Adapt the intensity depending of the light type
	float typeIntensity = 1;
	if (type == LightType::Directional)
		typeIntensity = 2;
	if (type == LightType::Ambient)
		typeIntensity = 1;
	else if (type == LightType::Point)
		typeIntensity = 2;
	else if (type == LightType::Spot)
		typeIntensity = 2;

	if (intensity > 1)
		intensity = 1;

	const RGBA& rgba = color.GetRGBA();
	const float lightColor[] = { rgba.r * intensity * typeIntensity, rgba.g * intensity * typeIntensity, rgba.b * intensity * typeIntensity, 1.0f };
	static const float zeroLight[] = { 0.0f, 0.0f, 0.0f, 1.0f };

	const float position[] = { -lightPosition.x, lightPosition.y, lightPosition.z, 1 };
	const float direction[] = { lightDirection.x, lightDirection.y, lightDirection.z, 1 };

	// Assign created components to GL_LIGHT0
	if (type == LightType::Directional)
	{
		glLightfv(GL_LIGHT0 + lightIndex, GL_AMBIENT, zeroLight);
		glLightfv(GL_LIGHT0 + lightIndex, GL_DIFFUSE, lightColor);
	}
	else if (type == LightType::Ambient)
	{
		glLightfv(GL_LIGHT0 + lightIndex, GL_AMBIENT, lightColor);
		glLightfv(GL_LIGHT0 + lightIndex, GL_DIFFUSE, zeroLight);
	}
	else
	{
		glLightfv(GL_LIGHT0 + lightIndex, GL_AMBIENT, zeroLight);
		glLightfv(GL_LIGHT0 + lightIndex, GL_DIFFUSE, lightColor);
	}
	if (type == LightType::Spot)
	{
		float cutOff[1] = { light.GetSpotAngle() };
		// Fixed pipeline does not support more than 90 degrees
		if (cutOff[0] > 90)
			cutOff[0] = 90;
		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_CUTOFF, cutOff);
		const float exponent[1] = { light.GetSpotSmoothness() * 128 };
		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_EXPONENT, exponent);

		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_DIRECTION, direction);
	}
	else
	{
		static const float zero[1] = { 0 };
		static const float defaultCutOff[1] = { 180 };
		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_CUTOFF, defaultCutOff);
		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_EXPONENT, zero);
		glLightfv(GL_LIGHT0 + lightIndex, GL_SPOT_DIRECTION, zeroLight);
	}

	glLightfv(GL_LIGHT0 + lightIndex, GL_SPECULAR, zeroLight);
	glLightfv(GL_LIGHT0 + lightIndex, GL_POSITION, position);
}

void RendererOpengl::DisableAllLight()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	for (int lightIndex = 0; lightIndex < maxLightCount; lightIndex++)
	{
		glDisable(GL_LIGHT0 + lightIndex);
	}
}

void RendererOpengl::Setlights(const LightsIndices& lightsIndices)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	DisableAllLight();
	const int lightCount = AssetManager::GetLightCount();

	int usedLightCount = 0;
	static const Vector3 zero = Vector3(0, 0, 0);

	for (int i = 0; i < lightCount; i++)
	{
		const Light* light = AssetManager::GetLight(i);
		if (light->m_type == LightType::Ambient && light->IsEnabled() && light->GetGameObjectRaw()->IsLocalActive())
		{
			SetLight(usedLightCount, *light, zero, zero);
			usedLightCount++;
			if (usedLightCount == maxLightCount)
				break;
		}
	}
	if (usedLightCount != maxLightCount)
	{
		for (size_t i = 0; i < lightsIndices.usedDirectionalLightCount; i++)
		{
			const Light* light = AssetManager::GetLight(lightsIndices.directionalLightIndices[i].x - 1);
			const Vector3 dir = light->GetTransformRaw()->GetBackward() * 1000;
			SetLight(usedLightCount, *light, dir, dir);

			usedLightCount++;
			if (usedLightCount == maxLightCount)
				break;
		}
	}
	if (usedLightCount != maxLightCount)
	{
		for (size_t i = 0; i < lightsIndices.usedPointLightCount; i++)
		{
			const Light* light = AssetManager::GetLight(lightsIndices.pointLightIndices[i].x - 1);
			SetLight(usedLightCount, *light, light->GetTransformRaw()->GetPosition(), zero);
			usedLightCount++;
			if (usedLightCount == maxLightCount)
				break;
		}
	}
	if (usedLightCount != maxLightCount)
	{
		for (size_t i = 0; i < lightsIndices.usedSpotLightCount; i++)
		{
			const Light* light = AssetManager::GetLight(lightsIndices.spotLightIndices[i].x - 1);
			Vector3 fwd = light->GetTransformRaw()->GetForward();
			fwd.x = -fwd.x;
			SetLight(usedLightCount, *light, light->GetTransformRaw()->GetPosition(), fwd);
			usedLightCount++;
			if (usedLightCount == maxLightCount)
				break;
		}
	}
}

void RendererOpengl::Clear(ClearMode mode)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (mode == ClearMode::Color_Depth)
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}
	else if (mode == ClearMode::Color)
	{
		glClear(GL_COLOR_BUFFER_BIT);
	}
	else if (mode == ClearMode::Depth)
	{
		glClear(GL_DEPTH_BUFFER_BIT/*| GL_STENCIL_BUFFER_BIT*/);
	}
}

void RendererOpengl::SetFog(bool active)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (m_isCoreProfile)
		return;

	if (active)
		glEnable(GL_FOG);
	else
		glDisable(GL_FOG);
}

void RendererOpengl::SetFogValues(float start, float end, const Color& color)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	fogStart = start;
	fogEnd = end;
	fogColor = color;
	if (m_isCoreProfile)
		return;

	glFogi(GL_FOG_MODE, GL_LINEAR);
	//glFogi(GL_FOG_MODE, GL_EXP);
	//glFogi(GL_FOG_MODE, GL_EXP2);
	glFogf(GL_FOG_DENSITY, 1.0f);
	glFogf(GL_FOG_START, start);
	glFogf(GL_FOG_END, end);
	const RGBA& rgba = color.GetRGBA();
	float floatColor[] = { rgba.r, rgba.g, rgba.b, 1.0f };

	glFogfv(GL_FOG_COLOR, floatColor);
}

unsigned int RendererOpengl::CreateVertexArray()
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	unsigned int id = 0;
	glGenVertexArrays(1, &id);
	return id;
}

void RendererOpengl::BindVertexArray(unsigned int bufferId)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	glBindVertexArray(bufferId);
}

void RendererOpengl::DeleteVertexArray(unsigned int bufferId)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	glDeleteVertexArrays(1, &bufferId);
}

void RendererOpengl::DeleteSubMeshData(MeshData::SubMesh& subMesh)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (subMesh.VAO != 0)
	{
		DeleteVertexArray(subMesh.VAO);
		subMesh.VAO = 0;
	}

	// The RHI owns the buffers and releases them here. This also makes the
	// function safe to call twice, from a reload and from the destructor.
	subMesh.m_vertexBuffer.reset();
	subMesh.m_indexBuffer.reset();
}

void RendererOpengl::UploadMeshData(MeshData& meshData)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	if (!m_rhiDevice)
	{
		Debug::PrintError("[Renderer] Cannot upload mesh data without an RHI device", true);
		return;
	}

// Disable warning about (void*) cast
#pragma warning( push )
#pragma warning( disable : 4312 )

	for (uint32_t i = 0; i < meshData.m_subMeshCount; i++)
	{
		const std::unique_ptr<MeshData::SubMesh>& newSubMesh = meshData.m_subMeshes[i];

		if (newSubMesh->VAO == 0)
			newSubMesh->VAO = CreateVertexArray();

		XASSERT(newSubMesh->VAO != 0, "VAO not created");

		glBindVertexArray(newSubMesh->VAO);

		// Vertex buffer, created through the RHI. The VAO is still set up with
		// raw GL because the draw path has not moved yet.
		if (newSubMesh->m_vertexBuffer && newSubMesh->m_vertexBuffer->GetSize() != newSubMesh->m_vertexMemSize)
			newSubMesh->m_vertexBuffer.reset();

		if (!newSubMesh->m_vertexBuffer)
		{
			bones::rhi::BufferDesc desc;
			desc.size = newSubMesh->m_vertexMemSize;
			desc.usage = bones::rhi::BufferUsage::Vertex;
			newSubMesh->m_vertexBuffer = m_rhiDevice->CreateBuffer(desc, newSubMesh->m_data);
		}
		else
		{
			m_rhiDevice->UpdateBuffer(*newSubMesh->m_vertexBuffer, newSubMesh->m_data, newSubMesh->m_vertexMemSize);
		}

		XASSERT(newSubMesh->m_vertexBuffer != nullptr, "Vertex buffer not created");
		if (!newSubMesh->m_vertexBuffer)
			continue;

		glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(newSubMesh->m_vertexBuffer->GetNativeHandle()));

		// The RHI contract uses 32-bit indices. Meshes may still keep 16-bit
		// indices on the CPU, so widen them for the GPU buffer. Quad submeshes
		// are expanded to two triangles per quad because GL_QUADS is not
		// available in a core profile.
		if (newSubMesh->m_index_count > 0)
		{
			std::vector<uint32_t> wideIndices;
			const void* indexData = newSubMesh->GetIndices();
			const uint32_t indexCount = newSubMesh->m_index_count;
			const bool expandQuads = newSubMesh->m_isQuad && indexCount % 4 == 0;
			if (newSubMesh->usesShortIndices || expandQuads)
			{
				const uint16_t* narrowIndices = newSubMesh->usesShortIndices ? static_cast<const uint16_t*>(newSubMesh->GetIndices()) : nullptr;
				const uint32_t* sourceIndices = newSubMesh->usesShortIndices ? nullptr : static_cast<const uint32_t*>(newSubMesh->GetIndices());
				const auto getIndex = [narrowIndices, sourceIndices](const uint32_t index) -> uint32_t
				{
					return narrowIndices != nullptr ? narrowIndices[index] : sourceIndices[index];
				};

				if (expandQuads)
				{
					wideIndices.reserve(static_cast<size_t>(indexCount) / 4 * 6);
					for (uint32_t quadIndex = 0; quadIndex < indexCount / 4; quadIndex++)
					{
						const uint32_t i0 = getIndex(quadIndex * 4 + 0);
						const uint32_t i1 = getIndex(quadIndex * 4 + 1);
						const uint32_t i2 = getIndex(quadIndex * 4 + 2);
						const uint32_t i3 = getIndex(quadIndex * 4 + 3);
						wideIndices.push_back(i0);
						wideIndices.push_back(i1);
						wideIndices.push_back(i2);
						wideIndices.push_back(i0);
						wideIndices.push_back(i2);
						wideIndices.push_back(i3);
					}
				}
				else
				{
					wideIndices.resize(indexCount);
					for (uint32_t index = 0; index < indexCount; index++)
						wideIndices[index] = narrowIndices[index];
				}
				indexData = wideIndices.data();
			}

			const uint64_t indexBufferSize = static_cast<uint64_t>(GetGpuIndexCount(*newSubMesh)) * sizeof(uint32_t);
			if (newSubMesh->m_indexBuffer && newSubMesh->m_indexBuffer->GetSize() != indexBufferSize)
				newSubMesh->m_indexBuffer.reset();

			if (!newSubMesh->m_indexBuffer)
			{
				bones::rhi::BufferDesc desc;
				desc.size = indexBufferSize;
				desc.usage = bones::rhi::BufferUsage::Index;
				newSubMesh->m_indexBuffer = m_rhiDevice->CreateBuffer(desc, indexData);
			}
			else
			{
				m_rhiDevice->UpdateBuffer(*newSubMesh->m_indexBuffer, indexData, indexBufferSize);
			}

			XASSERT(newSubMesh->m_indexBuffer != nullptr, "Index buffer not created");
			if (newSubMesh->m_indexBuffer)
			{
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(newSubMesh->m_indexBuffer->GetNativeHandle()));
			}
		}
		else
		{
			newSubMesh->m_indexBuffer.reset();
		}

		const VertexDescriptor& vertexDescriptorList = newSubMesh->m_vertexDescriptor;
		int stride = vertexDescriptorList.GetVertexSize();
		if constexpr (s_UseOpenGLFixedFunctions)
		{
			glEnableClientState(GL_VERTEX_ARRAY);
			glVertexPointer(3, GL_FLOAT, stride, (void*)vertexDescriptorList.GetPositionOffset());

			if (vertexDescriptorList.GetUvIndex() != -1)
			{
				glEnableClientState(GL_TEXTURE_COORD_ARRAY);
				glTexCoordPointer(2, GL_FLOAT, stride, (void*)vertexDescriptorList.GetUvOffset());
			}
			else
			{
				glDisableClientState(GL_TEXTURE_COORD_ARRAY);
			}

			if (vertexDescriptorList.GetNormalIndex() != -1)
			{
				glEnableClientState(GL_NORMAL_ARRAY);
				glNormalPointer(GL_FLOAT, stride, (void*)vertexDescriptorList.GetNormalOffset());
			}
			else
			{
				glDisableClientState(GL_NORMAL_ARRAY);
			}

			if (vertexDescriptorList.GetColorIndex() != -1)
			{
				glEnableClientState(GL_COLOR_ARRAY);
				glColorPointer(4, GL_FLOAT, stride, (void*)vertexDescriptorList.GetColorOffset());
			}
			else
			{
				glDisableClientState(GL_COLOR_ARRAY);
			}
		}
		else
		{
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, 3, GL_FLOAT, false, stride, (void*)vertexDescriptorList.GetPositionOffset());

			if (vertexDescriptorList.GetUvIndex() != -1)
			{
				glEnableVertexAttribArray(0);
				glVertexAttribPointer(0, 2, GL_FLOAT, false, stride, (void*)vertexDescriptorList.GetUvOffset());
			}
			else
			{
				glDisableVertexAttribArray(0);
			}

			if (vertexDescriptorList.GetNormalIndex() != -1)
			{
				glEnableVertexAttribArray(1);
				glVertexAttribPointer(1, 3, GL_FLOAT, false, stride, (void*)vertexDescriptorList.GetNormalOffset());
			}
			else
			{
				glDisableVertexAttribArray(1);
			}

			if (vertexDescriptorList.GetColorIndex() != -1)
			{
				glEnableVertexAttribArray(3);
				glVertexAttribPointer(3, 4, GL_FLOAT, false, stride, (void*)vertexDescriptorList.GetColorOffset());
			}
			else
			{
				glDisableVertexAttribArray(3);
			}
		}

		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}

#pragma warning( pop )
}

void RendererOpengl::UseShaderProgram(unsigned int programId)
{
	XASSERT(Engine::IsCalledFromMainThread(), "Function called from another thread");

	glUseProgram(programId); // Cannot remove this for now
}

int RendererOpengl::GetBufferTypeEnum(BufferType bufferType)
{
	int type = GL_REPEAT;
	switch (bufferType)
	{
	case BufferType::Array_Buffer:
		type = GL_ARRAY_BUFFER;
		break;
	case BufferType::Element_Array_Buffer:
		type = GL_ELEMENT_ARRAY_BUFFER;
		break;
	}
	return type;
}

// int RendererOpengl::GetBufferModeEnum(BufferMode bufferMode)
// {
// 	int mode = GL_STATIC_DRAW;
// 	switch (bufferMode)
// 	{
// 	case Static:
// 		mode = GL_STATIC_DRAW;
// 		break;
// 	case Dynamic:
// 		mode = GL_DYNAMIC_DRAW;
// 		break;
// 	}
// 	return mode;
// }

int RendererOpengl::GetWrapModeEnum(WrapMode wrapMode)
{
	int mode = GL_REPEAT;
	switch (wrapMode)
	{
	case WrapMode::ClampToEdge:
#if defined(_WIN32) || defined(_WIN64) || defined (__LINUX__)
		mode = GL_CLAMP_TO_EDGE;
#else
		mode = GL_CLAMP;
#endif
		break;
	case WrapMode::Repeat:
		mode = GL_REPEAT;
		break;
	}
	return mode;
}

// int RendererOpengl::GetCullFaceEnum(CullFace face)
// {
// 	int side = GL_BACK;
// 	switch (face)
// 	{
// 	case Front:
// 		side = GL_FRONT;
// 		break;
// 	case Back:
// 		side = GL_BACK;
// 		break;
// 	case Front_And_Back:
// 		side = GL_FRONT_AND_BACK;
// 		break;
// 	}
// 	return side;
// }

// float RendererOpengl::GetAnisotropicValueEnum(Texture::AnisotropicLevel level)
// {
// 	float anisotropicValue = 16;
// 	switch (level)
// 	{
// 	case Texture::X0:
// 		anisotropicValue = 1;
// 		break;
// 	case Texture::X2:
// 		anisotropicValue = 2;
// 		break;
// 	case Texture::X4:
// 		anisotropicValue = 4;
// 		break;
// 	case Texture::X8:
// 		anisotropicValue = 8;
// 		break;
// 	case Texture::X16:
// 		anisotropicValue = 16;
// 		break;
// 	}
// 	return anisotropicValue;
// }

// int RendererOpengl::GetDrawModeEnum(DrawMode drawMode)
// {
// 	int mode = GL_TRIANGLES;
// 	switch (drawMode)
// 	{
// 	case Patches:
// 		mode = GL_PATCHES;
// 		break;
// 	case Triangles:
// 		mode = GL_TRIANGLES;
// 		break;
// 	case Quads:
// 		mode = GL_QUADS;
// 		break;
// 	}

// 	return mode;
// }
#endif