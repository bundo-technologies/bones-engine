// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

// Two OpenGL RHI backends live in this file:
// - BONES_RHI_NIM (native build): thin adapter over the bones_rhi core C ABI
//   (modules/bones_rhi, bindings/rhi_core.h). The Nim library is linked by the
//   native build.
// - Otherwise (cross-compiled targets such as Windows or PS3): the
//   self-contained C++ OpenGL backend, kept until the Nim codegen exists for
//   every target.

#include "rhi_opengl.h"

#if !defined(__PS3__)

#if defined(BONES_RHI_NIM)

#if defined(__LINUX__)
#include <dlfcn.h>
#elif defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#endif

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

// The core C ABI is a plain C interface: give it C linkage when included from C++.
extern "C"
{
#include <bones_rhi/bindings/rhi_core.h>
}

namespace bones::rhi
{
namespace
{
	// -----------------------------------------------------------------------
	// GL entry point loader
	// -----------------------------------------------------------------------

	/**
	 * @brief Resolve an OpenGL entry point for the current context.
	 *
	 * bones_rhi loads every GL function through this callback, so the engine
	 * keeps owning the context/loader choice. The Qt editor does not
	 * initialize SDL video, therefore SDL_GL_GetProcAddress is not usable
	 * there and the platform GL entry point is used directly.
	 */
	void* GetGLProcAddress(const char* name)
	{
#if defined(__LINUX__)
		using GetProcAddressProc = void* (*)(const unsigned char*);
		static void* glLibrary = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
		static GetProcAddressProc getProcAddress = glLibrary != nullptr
			? reinterpret_cast<GetProcAddressProc>(dlsym(glLibrary, "glXGetProcAddressARB"))
			: nullptr;

		void* proc = getProcAddress != nullptr ? getProcAddress(reinterpret_cast<const unsigned char*>(name)) : nullptr;
		// Some drivers only return extensions from glXGetProcAddressARB.
		if (proc == nullptr && glLibrary != nullptr)
			proc = dlsym(glLibrary, name);
		return proc;
#elif defined(_WIN32) || defined(_WIN64)
		void* proc = reinterpret_cast<void*>(wglGetProcAddress(name));
		if (proc == nullptr || proc == reinterpret_cast<void*>(1) || proc == reinterpret_cast<void*>(2)
			|| proc == reinterpret_cast<void*>(3) || proc == reinterpret_cast<void*>(-1))
		{
			static HMODULE opengl32 = LoadLibraryA("opengl32.dll");
			if (opengl32 != nullptr)
				proc = reinterpret_cast<void*>(GetProcAddress(opengl32, name));
		}
		return proc;
#else
		(void)name;
		return nullptr;
#endif
	}

	void* OpenGLProcLoader(void* user, const char* name)
	{
		(void)user;
		return GetGLProcAddress(name);
	}

	// -----------------------------------------------------------------------
	// Enum helpers
	// -----------------------------------------------------------------------

	/**
	 * @brief Convert an engine enum to its bones_rhi C ABI counterpart.
	 *
	 * The C ABI mirrors the engine enum values on purpose (see rhi_core.h), so
	 * the conversion is a static cast of the underlying value.
	 */
	template <typename CoreType, typename EngineType>
	CoreType ToCore(const EngineType value)
	{
		return static_cast<CoreType>(static_cast<std::underlying_type_t<EngineType>>(value));
	}

	Backend ToEngineBackend(const RhiBackend backend)
	{
		switch (backend)
		{
		case RHI_BACKEND_VULKAN: return Backend::Vulkan;
		case RHI_BACKEND_RSX: return Backend::RSX;
		case RHI_BACKEND_OPENGL:
		default: return Backend::OpenGL;
		}
	}

	// -----------------------------------------------------------------------
	// Buffer
	// -----------------------------------------------------------------------

	class GLBuffer final : public Buffer
	{
	public:
		GLBuffer(const RhiDevice device, const BufferDesc& desc, const void* initialData)
			: m_device(device)
		{
			RhiCoreBufferDesc coreDesc{};
			coreDesc.size = desc.size;
			coreDesc.usage = ToCore<RhiBufferUsage>(desc.usage);
			coreDesc.debugName = desc.debugName;
			m_handle = rhi_core_create_buffer(device, &coreDesc, initialData);
		}

		~GLBuffer() override
		{
			if (m_handle != 0)
				rhi_core_destroy_buffer(m_handle);
		}

		void Update(const void* data, const uint64_t size, const uint64_t offset)
		{
			if (m_handle == 0 || data == nullptr || size == 0)
				return;

			rhi_core_update_buffer(m_device, m_handle, data, size, offset);
		}

		[[nodiscard]] uint64_t GetSize() const override
		{
			return m_handle != 0 ? rhi_core_buffer_size(m_handle) : 0;
		}

		[[nodiscard]] uintptr_t GetNativeHandle() const override
		{
			return m_handle != 0 ? rhi_core_buffer_native(m_handle) : 0;
		}

		[[nodiscard]] RhiBuffer GetHandle() const
		{
			return m_handle;
		}

	private:
		RhiDevice m_device = 0;
		RhiBuffer m_handle = 0;
	};

	// -----------------------------------------------------------------------
	// Texture
	// -----------------------------------------------------------------------

	class GLTexture final : public Texture
	{
	public:
		GLTexture(const RhiTexture handle, const TextureDesc& desc, const bool ownsHandle)
			: m_handle(handle), m_desc(desc), m_ownsHandle(ownsHandle) { }

		~GLTexture() override
		{
			if (m_ownsHandle && m_handle != 0)
				rhi_core_destroy_texture(m_handle);
		}

		[[nodiscard]] const TextureDesc& GetDesc() const override
		{
			return m_desc;
		}

		[[nodiscard]] uintptr_t GetNativeHandle() const override
		{
			return m_handle != 0 ? rhi_core_texture_native(m_handle) : 0;
		}

		[[nodiscard]] RhiTexture GetHandle() const
		{
			return m_handle;
		}

	private:
		RhiTexture m_handle = 0;
		TextureDesc m_desc;
		bool m_ownsHandle = false;
	};

	// -----------------------------------------------------------------------
	// Render target
	// -----------------------------------------------------------------------

	class GLRenderTarget final : public RenderTarget
	{
	public:
		GLRenderTarget(const RhiRenderTarget handle, const RenderTargetDesc& desc)
			: m_handle(handle), m_desc(desc)
		{
			TextureDesc colorDesc;
			colorDesc.width = desc.width;
			colorDesc.height = desc.height;
			colorDesc.format = desc.colorFormat;
			colorDesc.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
			colorDesc.debugName = desc.debugName;
			m_color = std::make_unique<GLTexture>(rhi_core_render_target_color(handle), colorDesc, false);

			const RhiTexture depthHandle = rhi_core_render_target_depth(handle);
			if (depthHandle != 0)
			{
				TextureDesc depthDesc;
				depthDesc.width = desc.width;
				depthDesc.height = desc.height;
				depthDesc.format = desc.depthFormat;
				depthDesc.usage = TextureUsage::DepthStencil;
				depthDesc.debugName = desc.debugName;
				m_depth = std::make_unique<GLTexture>(depthHandle, depthDesc, false);
			}

			const RhiTexture resolveHandle = rhi_core_render_target_resolve(handle);
			if (resolveHandle != 0)
			{
				TextureDesc resolveDesc = colorDesc;
				resolveDesc.sampleCount = 1;
				m_resolve = std::make_unique<GLTexture>(resolveHandle, resolveDesc, false);
			}
		}

		~GLRenderTarget() override
		{
			// The attachments are owned by the render target: only release the
			// wrappers, the backend destroys their handles with the target.
			m_resolve.reset();
			m_depth.reset();
			m_color.reset();
			if (m_handle != 0)
				rhi_core_destroy_render_target(m_handle);
		}

		[[nodiscard]] const RenderTargetDesc& GetDesc() const override
		{
			return m_desc;
		}

		Texture& GetColorTexture() override
		{
			return *m_color;
		}

		Texture* GetDepthTexture() override
		{
			return m_depth.get();
		}

		Texture* GetResolveTexture() override
		{
			return m_resolve.get();
		}

		bool Resolve() override
		{
			return rhi_core_render_target_resolve_now(m_handle) != 0;
		}

		[[nodiscard]] uintptr_t GetNativeHandle() const override
		{
			return rhi_core_render_target_native(m_handle);
		}

		[[nodiscard]] uintptr_t GetResolveNativeHandle() const override
		{
			return rhi_core_render_target_resolve_native(m_handle);
		}

	private:
		RhiRenderTarget m_handle = 0;
		RenderTargetDesc m_desc;
		std::unique_ptr<GLTexture> m_color;
		std::unique_ptr<GLTexture> m_depth;
		std::unique_ptr<GLTexture> m_resolve;
	};

	// -----------------------------------------------------------------------
	// Shader
	// -----------------------------------------------------------------------

	class GLShader final : public Shader
	{
	public:
		GLShader(const RhiDevice device, const ShaderDesc& desc)
			: m_stage(desc.stage)
		{
			RhiCoreShaderDesc coreDesc{};
			coreDesc.stage = ToCore<RhiShaderStage>(desc.stage);
			coreDesc.glslSource = desc.glslSource;
			coreDesc.spirv = desc.spirv;
			coreDesc.spirvSize = desc.spirvSize;
			coreDesc.entryPoint = desc.entryPoint;
			m_handle = rhi_core_create_shader(device, &coreDesc);
		}

		~GLShader() override
		{
			if (m_handle != 0)
				rhi_core_destroy_shader(m_handle);
		}

		[[nodiscard]] ShaderStage GetStage() const override
		{
			return m_stage;
		}

		[[nodiscard]] RhiShader GetHandle() const
		{
			return m_handle;
		}

	private:
		RhiShader m_handle = 0;
		ShaderStage m_stage = ShaderStage::Vertex;
	};

	// -----------------------------------------------------------------------
	// Pipeline
	// -----------------------------------------------------------------------

	class GLPipeline final : public Pipeline
	{
	public:
		GLPipeline(const RhiDevice device, const PipelineDesc& desc)
		{
			const GLShader* vertexShader = static_cast<const GLShader*>(desc.vertexShader);
			const GLShader* fragmentShader = static_cast<const GLShader*>(desc.fragmentShader);
			if (vertexShader == nullptr || fragmentShader == nullptr)
				return;
			if (vertexShader->GetHandle() == 0 || fragmentShader->GetHandle() == 0)
				return;

			std::vector<RhiCoreVertexAttribute> attributes;
			attributes.reserve(desc.vertexLayout.attributes.size());
			for (const VertexAttribute& attribute : desc.vertexLayout.attributes)
			{
				RhiCoreVertexAttribute coreAttribute{};
				coreAttribute.location = attribute.location;
				coreAttribute.format = ToCore<RhiFormat>(attribute.format);
				coreAttribute.offset = attribute.offset;
				attributes.push_back(coreAttribute);
			}

			std::vector<RhiCoreDescriptorBinding> bindings;
			bindings.reserve(desc.descriptorBindings.size());
			for (const DescriptorBinding& binding : desc.descriptorBindings)
			{
				RhiCoreDescriptorBinding coreBinding{};
				coreBinding.binding = binding.binding;
				coreBinding.type = ToCore<RhiDescriptorType>(binding.type);
				coreBinding.stages = ToCore<uint32_t>(binding.stages);
				coreBinding.setIndex = 0;
				bindings.push_back(coreBinding);
			}

			RhiCorePipelineDesc coreDesc{};
			coreDesc.vertexShader = vertexShader->GetHandle();
			coreDesc.fragmentShader = fragmentShader->GetHandle();
			coreDesc.vertexLayout.stride = desc.vertexLayout.stride;
			coreDesc.vertexLayout.attributeCount = static_cast<uint32_t>(attributes.size());
			coreDesc.vertexLayout.attributes = attributes.empty() ? nullptr : attributes.data();
			coreDesc.topology = ToCore<RhiTopology>(desc.topology);
			coreDesc.cullMode = ToCore<RhiCullMode>(desc.cullMode);
			coreDesc.frontFace = ToCore<RhiFrontFace>(desc.frontFace);
			coreDesc.depthTest = desc.depthTest ? 1 : 0;
			coreDesc.depthWrite = desc.depthWrite ? 1 : 0;
			coreDesc.depthCompare = ToCore<RhiCompareOp>(desc.depthCompare);
			coreDesc.blendMode = ToCore<RhiBlendMode>(desc.blendMode);
			coreDesc.colorFormat = ToCore<RhiFormat>(desc.colorFormat);
			coreDesc.depthFormat = ToCore<RhiFormat>(desc.depthFormat);
			coreDesc.descriptorBindingCount = static_cast<uint32_t>(bindings.size());
			coreDesc.descriptorBindings = bindings.empty() ? nullptr : bindings.data();
			coreDesc.sampleCount = 0; // The engine facade does not carry a sample count: 0 means 1.

			m_handle = rhi_core_create_pipeline(device, &coreDesc);
		}

		~GLPipeline() override
		{
			if (m_handle != 0)
				rhi_core_destroy_pipeline(m_handle);
		}

		[[nodiscard]] RhiPipeline GetHandle() const
		{
			return m_handle;
		}

	private:
		RhiPipeline m_handle = 0;
	};

	// -----------------------------------------------------------------------
	// Command list
	// -----------------------------------------------------------------------

	class GLCommandList final : public CommandList
	{
	public:
		explicit GLCommandList(const RhiCommandList handle)
			: m_handle(handle) { }

		~GLCommandList() override
		{
			if (m_handle != 0)
				rhi_core_destroy_command_list(m_handle);
		}

		void Begin() override
		{
			rhi_core_cmd_begin(m_handle);
		}

		void End() override
		{
			rhi_core_cmd_end(m_handle);
		}

		void BeginRenderPass(const RenderPassDesc& desc) override
		{
			RhiCoreRenderPassDesc coreDesc{};
			coreDesc.colorTarget = desc.colorTarget != nullptr ? static_cast<GLTexture*>(desc.colorTarget)->GetHandle() : 0;
			coreDesc.depthTarget = desc.depthTarget != nullptr ? static_cast<GLTexture*>(desc.depthTarget)->GetHandle() : 0;
			coreDesc.colorLoadOp = ToCore<RhiLoadOp>(desc.colorLoadOp);
			coreDesc.colorStoreOp = ToCore<RhiStoreOp>(desc.colorStoreOp);
			coreDesc.depthLoadOp = ToCore<RhiLoadOp>(desc.depthLoadOp);
			coreDesc.depthStoreOp = ToCore<RhiStoreOp>(desc.depthStoreOp);
			coreDesc.clear.r = desc.clear.r;
			coreDesc.clear.g = desc.clear.g;
			coreDesc.clear.b = desc.clear.b;
			coreDesc.clear.a = desc.clear.a;
			coreDesc.clear.depth = desc.clear.depth;
			coreDesc.clear.stencil = desc.clear.stencil;
			rhi_core_cmd_begin_pass(m_handle, &coreDesc);
		}

		void EndRenderPass() override
		{
			rhi_core_cmd_end_pass(m_handle);
		}

		void SetViewport(const Viewport& viewport) override
		{
			RhiCoreViewport coreViewport{};
			coreViewport.x = viewport.x;
			coreViewport.y = viewport.y;
			coreViewport.width = viewport.width;
			coreViewport.height = viewport.height;
			coreViewport.minDepth = viewport.minDepth;
			coreViewport.maxDepth = viewport.maxDepth;
			rhi_core_cmd_set_viewport(m_handle, &coreViewport);
		}

		void BindPipeline(Pipeline& pipeline) override
		{
			rhi_core_cmd_bind_pipeline(m_handle, static_cast<GLPipeline&>(pipeline).GetHandle());
		}

		void BindVertexBuffer(Buffer& buffer) override
		{
			rhi_core_cmd_bind_vertex_buffer(m_handle, static_cast<GLBuffer&>(buffer).GetHandle());
		}

		void BindIndexBuffer(Buffer& buffer) override
		{
			rhi_core_cmd_bind_index_buffer(m_handle, static_cast<GLBuffer&>(buffer).GetHandle());
		}

		void BindUniformBuffer(const uint32_t slot, Buffer& buffer, const uint64_t offset, const uint64_t size) override
		{
			rhi_core_cmd_bind_uniform_buffer(m_handle, slot, static_cast<GLBuffer&>(buffer).GetHandle(), offset, size);
		}

		void BindTexture(const uint32_t slot, Texture& texture) override
		{
			rhi_core_cmd_bind_texture(m_handle, slot, static_cast<GLTexture&>(texture).GetHandle());
		}

		void Draw(const uint32_t vertexCount, const uint32_t firstVertex) override
		{
			rhi_core_cmd_draw(m_handle, vertexCount, firstVertex);
		}

		void DrawIndexed(const uint32_t indexCount, const uint32_t firstIndex) override
		{
			rhi_core_cmd_draw_indexed(m_handle, indexCount, firstIndex);
		}

		[[nodiscard]] RhiCommandList GetHandle() const
		{
			return m_handle;
		}

	private:
		RhiCommandList m_handle = 0;
	};

	// -----------------------------------------------------------------------
	// Device
	// -----------------------------------------------------------------------

	class OpenGLDevice final : public Device
	{
	public:
		explicit OpenGLDevice(const RhiDevice device) : m_device(device) { }

		~OpenGLDevice() override
		{
			if (m_device != 0)
				rhi_core_destroy_device(m_device);
		}

		[[nodiscard]] Backend GetBackend() const override
		{
			return ToEngineBackend(rhi_core_backend(m_device));
		}

		[[nodiscard]] const char* GetDeviceName() const override
		{
			const char* name = rhi_core_device_name(m_device);
			return name != nullptr ? name : "";
		}

		[[nodiscard]] const char* GetApiVersion() const override
		{
			const char* version = rhi_core_api_version(m_device);
			return version != nullptr ? version : "";
		}

		[[nodiscard]] int GetMaxTextureSize() const override
		{
			return static_cast<int>(rhi_core_max_texture_size(m_device));
		}

		std::unique_ptr<Buffer> CreateBuffer(const BufferDesc& desc, const void* initialData) override
		{
			if (m_device == 0 || desc.size == 0)
				return nullptr;

			auto buffer = std::make_unique<GLBuffer>(m_device, desc, initialData);
			if (buffer->GetHandle() == 0)
				return nullptr;
			return buffer;
		}

		void UpdateBuffer(Buffer& buffer, const void* data, const uint64_t size, const uint64_t offset) override
		{
			static_cast<GLBuffer&>(buffer).Update(data, size, offset);
		}

		std::unique_ptr<Texture> CreateTexture(const TextureDesc& desc, const void* initialData) override
		{
			if (m_device == 0)
				return nullptr;

			RhiCoreTextureDesc coreDesc{};
			coreDesc.width = desc.width;
			coreDesc.height = desc.height;
			coreDesc.format = ToCore<RhiFormat>(desc.format);
			coreDesc.usage = static_cast<uint32_t>(desc.usage);
			coreDesc.minFilter = ToCore<RhiFilter>(desc.minFilter);
			coreDesc.magFilter = ToCore<RhiFilter>(desc.magFilter);
			coreDesc.wrap = ToCore<RhiWrapMode>(desc.wrap);
			coreDesc.sampleCount = desc.sampleCount;
			coreDesc.debugName = desc.debugName;

			const RhiTexture handle = rhi_core_create_texture(m_device, &coreDesc, initialData);
			if (handle == 0)
				return nullptr;
			return std::make_unique<GLTexture>(handle, desc, true);
		}

		std::unique_ptr<RenderTarget> CreateRenderTarget(const RenderTargetDesc& desc) override
		{
			if (m_device == 0)
				return nullptr;

			RhiCoreRenderTargetDesc coreDesc{};
			coreDesc.width = desc.width;
			coreDesc.height = desc.height;
			coreDesc.colorFormat = ToCore<RhiFormat>(desc.colorFormat);
			coreDesc.depthFormat = ToCore<RhiFormat>(desc.depthFormat);
			coreDesc.sampleCount = desc.sampleCount;
			coreDesc.debugName = desc.debugName;

			const RhiRenderTarget handle = rhi_core_create_render_target(m_device, &coreDesc);
			if (handle == 0)
				return nullptr;
			return std::make_unique<GLRenderTarget>(handle, desc);
		}

		std::unique_ptr<Shader> CreateShader(const ShaderDesc& desc) override
		{
			if (m_device == 0)
				return nullptr;

			auto shader = std::make_unique<GLShader>(m_device, desc);
			if (shader->GetHandle() == 0)
				return nullptr;
			return shader;
		}

		std::unique_ptr<Pipeline> CreatePipeline(const PipelineDesc& desc) override
		{
			if (m_device == 0)
				return nullptr;

			auto pipeline = std::make_unique<GLPipeline>(m_device, desc);
			if (pipeline->GetHandle() == 0)
				return nullptr;
			return pipeline;
		}

		std::unique_ptr<CommandList> CreateCommandList() override
		{
			if (m_device == 0)
				return nullptr;

			const RhiCommandList handle = rhi_core_create_command_list(m_device);
			if (handle == 0)
				return nullptr;
			return std::make_unique<GLCommandList>(handle);
		}

		void Submit(CommandList& commandList) override
		{
			rhi_core_submit(m_device, static_cast<GLCommandList&>(commandList).GetHandle());
		}

		void WaitIdle() override
		{
			rhi_core_wait_idle(m_device);
		}

		bool ReadTexture(Texture& texture, void* outData, const size_t outSize) override
		{
			return rhi_core_read_texture(m_device, static_cast<GLTexture&>(texture).GetHandle(), outData, outSize) != 0;
		}

	private:
		RhiDevice m_device = 0;
	};
}

/**
 * @brief Create the OpenGL RHI device on top of the bones_rhi core C ABI.
 */
std::unique_ptr<Device> CreateOpenGLDevice()
{
	const RhiDevice device = rhi_core_gl_create_device(OpenGLProcLoader, nullptr);
	if (device == 0)
		return nullptr;
	return std::make_unique<OpenGLDevice>(device);
}

} // namespace bones::rhi


#else

#include <glad/gl.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace bones::rhi
{
namespace
{

struct TextureFormatInfo
{
	GLint internalFormat = 0;
	GLenum format = 0;
	GLenum type = 0;
};

bool GetTextureFormatInfo(Format format, TextureFormatInfo& out)
{
	switch (format)
	{
	case Format::R8_UNorm:
		out = { GL_R8, GL_RED, GL_UNSIGNED_BYTE };
		return true;
	case Format::R8G8B8A8_UNorm:
		out = { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE };
		return true;
	case Format::R8G8B8A8_SRGB:
		out = { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE };
		return true;
	case Format::R32_Float:
		out = { GL_R32F, GL_RED, GL_FLOAT };
		return true;
	case Format::D24_UNorm_S8_UInt:
		out = { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 };
		return true;
	case Format::D32_Float:
		out = { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT };
		return true;
	default:
		return false;
	}
}

bool GetAttributeFormat(Format format, GLint& components, GLenum& type, bool& normalized)
{
	normalized = false;
	type = GL_FLOAT;
	switch (format)
	{
	case Format::R32_Float:
		components = 1;
		return true;
	case Format::R32G32_Float:
		components = 2;
		return true;
	case Format::R32G32B32_Float:
		components = 3;
		return true;
	case Format::R32G32B32A32_Float:
		components = 4;
		return true;
	default:
		return false;
	}
}

/**
 * @brief Clamp a requested sample count to what the current context supports.
 *
 * GL_MAX_SAMPLES exists since GL 3.0. The result is the largest power of two
 * not above the driver limit and never above 8, or 1 when the query fails or
 * multisampling is unsupported.
 */
uint32_t ClampSampleCount(uint32_t requested)
{
	if (requested <= 1)
		return 1;

	GLint maxSamples = 0;
	glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
	uint32_t supported = 1;
	while (supported < 8 && supported * 2 <= static_cast<uint32_t>(std::max<GLint>(maxSamples, 1)))
		supported *= 2;

	return std::min(requested, supported);
}

GLenum ToGLTopology(Topology topology)
{
	switch (topology)
	{
	case Topology::LineList:
		return GL_LINES;
	case Topology::PointList:
		return GL_POINTS;
	case Topology::TriangleList:
	default:
		return GL_TRIANGLES;
	}
}

GLenum ToGLCompare(CompareOp compare)
{
	switch (compare)
	{
	case CompareOp::Never:
		return GL_NEVER;
	case CompareOp::Equal:
		return GL_EQUAL;
	case CompareOp::LessEqual:
		return GL_LEQUAL;
	case CompareOp::Greater:
		return GL_GREATER;
	case CompareOp::GreaterEqual:
		return GL_GEQUAL;
	case CompareOp::Always:
		return GL_ALWAYS;
	case CompareOp::Less:
	default:
		return GL_LESS;
	}
}

GLenum ToGLStage(ShaderStage stage)
{
	switch (stage)
	{
	case ShaderStage::Vertex:
		return GL_VERTEX_SHADER;
	case ShaderStage::Fragment:
		return GL_FRAGMENT_SHADER;
	case ShaderStage::Compute:
		return GL_COMPUTE_SHADER;
	default:
		return 0;
	}
}

class GLBuffer final : public Buffer
{
public:
	explicit GLBuffer(const BufferDesc& desc) : m_desc(desc) { }

	~GLBuffer() override
	{
		if (m_id != 0)
			glDeleteBuffers(1, &m_id);
	}

	bool Create(const void* initialData)
	{
		if (m_desc.size == 0)
			return false;

		glGenBuffers(1, &m_id);
		if (m_id == 0)
			return false;

		const GLenum target = GetTarget();
		glBindBuffer(target, m_id);
		glBufferData(target, static_cast<GLsizeiptr>(m_desc.size), initialData, m_desc.usage == BufferUsage::Uniform ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
		glBindBuffer(target, 0);
		return true;
	}

	void Update(const void* data, uint64_t size, uint64_t offset)
	{
		if (m_id == 0 || data == nullptr || size == 0 || offset + size > m_desc.size)
			return;

		const GLenum target = GetTarget();
		glBindBuffer(target, m_id);
		glBufferSubData(target, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(size), data);
		glBindBuffer(target, 0);
	}

	[[nodiscard]] uint64_t GetSize() const override
	{
		return m_desc.size;
	}

	[[nodiscard]] uintptr_t GetNativeHandle() const override
	{
		return static_cast<uintptr_t>(m_id);
	}

	[[nodiscard]] GLuint GetId() const
	{
		return m_id;
	}

	[[nodiscard]] BufferUsage GetUsage() const
	{
		return m_desc.usage;
	}

private:
	[[nodiscard]] GLenum GetTarget() const
	{
		switch (m_desc.usage)
		{
		case BufferUsage::Index:
			return GL_ELEMENT_ARRAY_BUFFER;
		case BufferUsage::Uniform:
			return GL_UNIFORM_BUFFER;
		case BufferUsage::Vertex:
		default:
			return GL_ARRAY_BUFFER;
		}
	}

	BufferDesc m_desc;
	GLuint m_id = 0;
};

class GLTexture final : public Texture
{
public:
	explicit GLTexture(const TextureDesc& desc) : m_desc(desc) { }

	~GLTexture() override
	{
		if (m_id != 0)
			glDeleteTextures(1, &m_id);
	}

	bool Create(const void* initialData)
	{
		TextureFormatInfo info;
		if (m_desc.width == 0 || m_desc.height == 0 || !GetTextureFormatInfo(m_desc.format, info))
			return false;
		m_desc.sampleCount = ClampSampleCount(m_desc.sampleCount);
		if (m_desc.sampleCount == 0 || (m_desc.sampleCount > 1 && (m_desc.sampleCount & (m_desc.sampleCount - 1)) != 0))
			return false;

		const bool multisampled = m_desc.sampleCount > 1;
		if (multisampled && initialData != nullptr)
			return false;

		glGenTextures(1, &m_id);
		if (m_id == 0)
			return false;

		const GLenum target = multisampled ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
		glBindTexture(target, m_id);
		if (multisampled)
		{
			glTexImage2DMultisample(target, static_cast<GLsizei>(m_desc.sampleCount), info.internalFormat,
				static_cast<GLsizei>(m_desc.width), static_cast<GLsizei>(m_desc.height), GL_TRUE);
		}
		else
		{
			glTexImage2D(target, 0, info.internalFormat,
				static_cast<GLsizei>(m_desc.width), static_cast<GLsizei>(m_desc.height),
				0, info.format, info.type, initialData);

			const GLint minFilter = m_desc.minFilter == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
			const GLint magFilter = m_desc.magFilter == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
			const GLint wrap = m_desc.wrap == WrapMode::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
			glTexParameteri(target, GL_TEXTURE_MIN_FILTER, minFilter);
			glTexParameteri(target, GL_TEXTURE_MAG_FILTER, magFilter);
			glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
			glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
		}
		glBindTexture(target, 0);

		return true;
	}

	[[nodiscard]] const TextureDesc& GetDesc() const override
	{
		return m_desc;
	}

	[[nodiscard]] uintptr_t GetNativeHandle() const override
	{
		return static_cast<uintptr_t>(m_id);
	}

	[[nodiscard]] GLuint GetId() const
	{
		return m_id;
	}

private:
	TextureDesc m_desc;
	GLuint m_id = 0;
};

class GLRenderTarget final : public RenderTarget
{
public:
	explicit GLRenderTarget(const RenderTargetDesc& desc) : m_desc(desc) { }

	~GLRenderTarget() override
	{
		if (m_resolveFramebuffer != 0)
			glDeleteFramebuffers(1, &m_resolveFramebuffer);
		if (m_framebuffer != 0)
			glDeleteFramebuffers(1, &m_framebuffer);
	}

	bool Create()
	{
		if (m_desc.width == 0 || m_desc.height == 0)
			return false;
		// Keep the stored description, the attached textures, the resolve
		// texture and the framebuffer sample counts coherent.
		m_desc.sampleCount = ClampSampleCount(m_desc.sampleCount);
		if (m_desc.sampleCount == 0 || (m_desc.sampleCount > 1 && (m_desc.sampleCount & (m_desc.sampleCount - 1)) != 0))
			return false;

		TextureDesc colorDesc;
		colorDesc.width = m_desc.width;
		colorDesc.height = m_desc.height;
		colorDesc.format = m_desc.colorFormat;
		colorDesc.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
		colorDesc.sampleCount = m_desc.sampleCount;
		colorDesc.debugName = m_desc.debugName;

		m_color = std::make_unique<GLTexture>(colorDesc);
		if (!m_color->Create(nullptr))
			return false;

		if (m_desc.depthFormat != Format::Undefined)
		{
			TextureDesc depthDesc;
			depthDesc.width = m_desc.width;
			depthDesc.height = m_desc.height;
			depthDesc.format = m_desc.depthFormat;
			depthDesc.usage = TextureUsage::DepthStencil;
			depthDesc.sampleCount = m_desc.sampleCount;
			depthDesc.debugName = m_desc.debugName;

			m_depth = std::make_unique<GLTexture>(depthDesc);
			if (!m_depth->Create(nullptr))
				return false;
		}

		if (m_desc.sampleCount > 1)
		{
			TextureDesc resolveDesc = colorDesc;
			resolveDesc.sampleCount = 1;

			m_resolve = std::make_unique<GLTexture>(resolveDesc);
			if (!m_resolve->Create(nullptr))
				return false;
		}

		const GLenum attachmentTarget = m_desc.sampleCount > 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

		glGenFramebuffers(1, &m_framebuffer);
		if (m_framebuffer == 0)
			return false;

		glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, attachmentTarget, m_color->GetId(), 0);

		if (m_depth)
		{
			const GLenum attachment = m_desc.depthFormat == Format::D24_UNorm_S8_UInt
				? GL_DEPTH_STENCIL_ATTACHMENT
				: GL_DEPTH_ATTACHMENT;
			glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, attachmentTarget, m_depth->GetId(), 0);
		}

		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			return false;
		}

		if (m_resolve)
		{
			glGenFramebuffers(1, &m_resolveFramebuffer);
			if (m_resolveFramebuffer == 0)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				return false;
			}

			glBindFramebuffer(GL_FRAMEBUFFER, m_resolveFramebuffer);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_resolve->GetId(), 0);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				return false;
			}
		}

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		return true;
	}

	[[nodiscard]] const RenderTargetDesc& GetDesc() const override
	{
		return m_desc;
	}

	Texture& GetColorTexture() override
	{
		return *m_color;
	}

	Texture* GetDepthTexture() override
	{
		return m_depth.get();
	}

	Texture* GetResolveTexture() override
	{
		return m_resolve.get();
	}

	bool Resolve() override
	{
		if (m_desc.sampleCount <= 1)
			return true;
		if (m_framebuffer == 0 || m_resolveFramebuffer == 0)
			return false;

		GLint previousRead = 0;
		GLint previousDraw = 0;
		glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);

		glBindFramebuffer(GL_READ_FRAMEBUFFER, m_framebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_resolveFramebuffer);
		glBlitFramebuffer(0, 0, static_cast<GLint>(m_desc.width), static_cast<GLint>(m_desc.height),
			0, 0, static_cast<GLint>(m_desc.width), static_cast<GLint>(m_desc.height),
			GL_COLOR_BUFFER_BIT, GL_LINEAR);

		glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousRead));
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDraw));
		return true;
	}

	[[nodiscard]] uintptr_t GetNativeHandle() const override
	{
		return static_cast<uintptr_t>(m_framebuffer);
	}

	[[nodiscard]] uintptr_t GetResolveNativeHandle() const override
	{
		return static_cast<uintptr_t>(m_resolveFramebuffer != 0 ? m_resolveFramebuffer : m_framebuffer);
	}

private:
	RenderTargetDesc m_desc;
	std::unique_ptr<GLTexture> m_color;
	std::unique_ptr<GLTexture> m_depth;
	std::unique_ptr<GLTexture> m_resolve;
	GLuint m_framebuffer = 0;
	GLuint m_resolveFramebuffer = 0;
};

class GLShader final : public Shader
{
public:
	explicit GLShader(const ShaderDesc& desc) : m_desc(desc) { }

	~GLShader() override
	{
		if (m_id != 0)
			glDeleteShader(m_id);
	}

	bool Create()
	{
		if (m_desc.glslSource == nullptr || (m_desc.stage != ShaderStage::Vertex && m_desc.stage != ShaderStage::Fragment))
			return false;

		const GLenum stage = ToGLStage(m_desc.stage);
		if (stage == 0)
			return false;

		m_id = glCreateShader(stage);
		if (m_id == 0)
			return false;

		glShaderSource(m_id, 1, &m_desc.glslSource, nullptr);
		glCompileShader(m_id);

		GLint compiled = GL_FALSE;
		glGetShaderiv(m_id, GL_COMPILE_STATUS, &compiled);
		if (compiled != GL_TRUE)
		{
			glDeleteShader(m_id);
			m_id = 0;
			return false;
		}
		return true;
	}

	[[nodiscard]] ShaderStage GetStage() const override
	{
		return m_desc.stage;
	}

	[[nodiscard]] GLuint GetId() const
	{
		return m_id;
	}

private:
	ShaderDesc m_desc;
	GLuint m_id = 0;
};

class GLPipeline final : public Pipeline
{
public:
	explicit GLPipeline(const PipelineDesc& desc) : m_desc(desc) { }

	~GLPipeline() override
	{
		if (m_program != 0)
			glDeleteProgram(m_program);
	}

	bool Create()
	{
		if (m_desc.vertexShader == nullptr || m_desc.fragmentShader == nullptr)
			return false;

		const GLuint vertexShader = static_cast<GLShader*>(m_desc.vertexShader)->GetId();
		const GLuint fragmentShader = static_cast<GLShader*>(m_desc.fragmentShader)->GetId();
		if (vertexShader == 0 || fragmentShader == 0)
			return false;

		m_program = glCreateProgram();
		if (m_program == 0)
			return false;

		glAttachShader(m_program, vertexShader);
		glAttachShader(m_program, fragmentShader);
		glLinkProgram(m_program);

		GLint linked = GL_FALSE;
		glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
		if (linked != GL_TRUE)
		{
			glDeleteProgram(m_program);
			m_program = 0;
			return false;
		}
		return true;
	}

	[[nodiscard]] GLuint GetProgram() const
	{
		return m_program;
	}

	[[nodiscard]] const PipelineDesc& GetDesc() const
	{
		return m_desc;
	}

private:
	PipelineDesc m_desc;
	GLuint m_program = 0;
};

class GLCommandList final : public CommandList
{
public:
	GLCommandList() = default;

	~GLCommandList() override
	{
		if (m_vao != 0)
			glDeleteVertexArrays(1, &m_vao);
		if (m_passFramebuffer != 0)
			glDeleteFramebuffers(1, &m_passFramebuffer);
	}

	void Begin() override
	{
		if (m_vao == 0)
			glGenVertexArrays(1, &m_vao);
		glBindVertexArray(m_vao);
	}

	void End() override
	{
		glBindVertexArray(0);
	}

	void BeginRenderPass(const RenderPassDesc& desc) override
	{
		m_inPass = false;

		if (desc.colorTarget != nullptr)
		{
			GLTexture& color = static_cast<GLTexture&>(*desc.colorTarget);
			if (m_passFramebuffer == 0)
				glGenFramebuffers(1, &m_passFramebuffer);

			glBindFramebuffer(GL_FRAMEBUFFER, m_passFramebuffer);
			const GLenum colorTargetType = color.GetDesc().sampleCount > 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, colorTargetType, color.GetId(), 0);

			if (desc.depthTarget != nullptr)
			{
				GLTexture& depth = static_cast<GLTexture&>(*desc.depthTarget);
				const GLenum attachment = depth.GetDesc().format == Format::D24_UNorm_S8_UInt ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
				const GLenum depthTargetType = depth.GetDesc().sampleCount > 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
				glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, depthTargetType, depth.GetId(), 0);
			}

			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				return;
			}

			Viewport viewport;
			viewport.width = static_cast<float>(color.GetDesc().width);
			viewport.height = static_cast<float>(color.GetDesc().height);
			SetViewport(viewport);
		}
		else
		{
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
		}

		GLbitfield clearMask = 0;
		if (desc.colorLoadOp == LoadOp::Clear)
		{
			glClearColor(desc.clear.r, desc.clear.g, desc.clear.b, desc.clear.a);
			clearMask |= GL_COLOR_BUFFER_BIT;
		}
		if (desc.depthLoadOp == LoadOp::Clear)
		{
			glClearDepth(desc.clear.depth);
			glClearStencil(static_cast<GLint>(desc.clear.stencil));
			clearMask |= GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
		}
		if (clearMask != 0)
			glClear(clearMask);

		m_inPass = true;
	}

	void EndRenderPass() override
	{
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		m_inPass = false;
	}

	void SetViewport(const Viewport& viewport) override
	{
		glViewport(static_cast<GLint>(viewport.x), static_cast<GLint>(viewport.y),
			static_cast<GLsizei>(viewport.width), static_cast<GLsizei>(viewport.height));
		glDepthRange(viewport.minDepth, viewport.maxDepth);
	}

	void BindPipeline(Pipeline& pipeline) override
	{
		GLPipeline& glPipeline = static_cast<GLPipeline&>(pipeline);
		m_pipeline = &glPipeline;
		const PipelineDesc& desc = glPipeline.GetDesc();

		glUseProgram(glPipeline.GetProgram());

		if (desc.depthTest)
			glEnable(GL_DEPTH_TEST);
		else
			glDisable(GL_DEPTH_TEST);
		glDepthMask(desc.depthWrite ? GL_TRUE : GL_FALSE);
		glDepthFunc(ToGLCompare(desc.depthCompare));

		if (desc.cullMode == CullMode::None)
		{
			glDisable(GL_CULL_FACE);
		}
		else
		{
			glEnable(GL_CULL_FACE);
			glCullFace(desc.cullMode == CullMode::Front ? GL_FRONT : GL_BACK);
		}
		glFrontFace(desc.frontFace == FrontFace::Clockwise ? GL_CW : GL_CCW);

		if (desc.blendMode == BlendMode::AlphaBlend)
		{
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		}
		else
		{
			glDisable(GL_BLEND);
		}

		ApplyVertexLayout();
	}

	void BindVertexBuffer(Buffer& buffer) override
	{
		GLBuffer& glBuffer = static_cast<GLBuffer&>(buffer);
		if (glBuffer.GetUsage() != BufferUsage::Vertex)
			return;

		m_vertexBuffer = &glBuffer;
		glBindVertexArray(m_vao);
		glBindBuffer(GL_ARRAY_BUFFER, glBuffer.GetId());
		ApplyVertexLayout();
	}

	void BindIndexBuffer(Buffer& buffer) override
	{
		GLBuffer& glBuffer = static_cast<GLBuffer&>(buffer);
		if (glBuffer.GetUsage() != BufferUsage::Index)
			return;

		glBindVertexArray(m_vao);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, glBuffer.GetId());
	}

	void BindUniformBuffer(uint32_t slot, Buffer& buffer, uint64_t offset, uint64_t size) override
	{
		const GLuint id = static_cast<GLBuffer&>(buffer).GetId();
		if (size > 0)
			glBindBufferRange(GL_UNIFORM_BUFFER, slot, id, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(size));
		else
			glBindBufferBase(GL_UNIFORM_BUFFER, slot, id);
	}

	void BindTexture(uint32_t slot, Texture& texture) override
	{
		glActiveTexture(GL_TEXTURE0 + slot);
		glBindTexture(GL_TEXTURE_2D, static_cast<GLTexture&>(texture).GetId());
	}

	void Draw(uint32_t vertexCount, uint32_t firstVertex) override
	{
		if (!m_inPass || m_pipeline == nullptr)
			return;
		glDrawArrays(ToGLTopology(m_pipeline->GetDesc().topology), static_cast<GLint>(firstVertex), static_cast<GLsizei>(vertexCount));
	}

	void DrawIndexed(uint32_t indexCount, uint32_t firstIndex) override
	{
		if (!m_inPass || m_pipeline == nullptr)
			return;

		const void* offset = reinterpret_cast<const void*>(static_cast<uintptr_t>(firstIndex) * sizeof(uint32_t));
		glDrawElements(ToGLTopology(m_pipeline->GetDesc().topology), static_cast<GLsizei>(indexCount), GL_UNSIGNED_INT, offset);
	}

private:
	void ApplyVertexLayout()
	{
		if (m_pipeline == nullptr || m_vertexBuffer == nullptr)
			return;

		glBindVertexArray(m_vao);
		for (GLuint location = 0; location < 16; ++location)
			glDisableVertexAttribArray(location);

		const VertexLayout& layout = m_pipeline->GetDesc().vertexLayout;
		for (const VertexAttribute& attribute : layout.attributes)
		{
			GLint components = 0;
			GLenum type = 0;
			bool normalized = false;
			if (!GetAttributeFormat(attribute.format, components, type, normalized))
				continue;

			glEnableVertexAttribArray(attribute.location);
			glVertexAttribPointer(attribute.location, components, type, normalized ? GL_TRUE : GL_FALSE,
				static_cast<GLsizei>(layout.stride),
				reinterpret_cast<const void*>(static_cast<uintptr_t>(attribute.offset)));
		}
	}

	GLuint m_vao = 0;
	GLuint m_passFramebuffer = 0;
	GLPipeline* m_pipeline = nullptr;
	GLBuffer* m_vertexBuffer = nullptr;
	bool m_inPass = false;
};

class OpenGLDevice final : public Device
{
public:
	OpenGLDevice()
	{
		const char* deviceName = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
		const char* apiVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
		m_deviceName = deviceName != nullptr ? deviceName : "OpenGL";
		m_apiVersion = apiVersion != nullptr ? apiVersion : "";

		GLint maxTextureSize = 0;
		glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
		m_maxTextureSize = static_cast<int>(maxTextureSize);
	}

	[[nodiscard]] Backend GetBackend() const override
	{
		return Backend::OpenGL;
	}

	[[nodiscard]] const char* GetDeviceName() const override
	{
		return m_deviceName.c_str();
	}

	[[nodiscard]] const char* GetApiVersion() const override
	{
		return m_apiVersion.c_str();
	}

	[[nodiscard]] int GetMaxTextureSize() const override
	{
		return m_maxTextureSize;
	}

	std::unique_ptr<Buffer> CreateBuffer(const BufferDesc& desc, const void* initialData) override
	{
		auto buffer = std::make_unique<GLBuffer>(desc);
		if (!buffer->Create(initialData))
			return nullptr;
		return buffer;
	}

	void UpdateBuffer(Buffer& buffer, const void* data, uint64_t size, uint64_t offset) override
	{
		static_cast<GLBuffer&>(buffer).Update(data, size, offset);
	}

	std::unique_ptr<Texture> CreateTexture(const TextureDesc& desc, const void* initialData) override
	{
		auto texture = std::make_unique<GLTexture>(desc);
		if (!texture->Create(initialData))
			return nullptr;
		return texture;
	}

	std::unique_ptr<RenderTarget> CreateRenderTarget(const RenderTargetDesc& desc) override
	{
		auto target = std::make_unique<GLRenderTarget>(desc);
		if (!target->Create())
			return nullptr;
		return target;
	}

	std::unique_ptr<Shader> CreateShader(const ShaderDesc& desc) override
	{
		auto shader = std::make_unique<GLShader>(desc);
		if (!shader->Create())
			return nullptr;
		return shader;
	}

	std::unique_ptr<Pipeline> CreatePipeline(const PipelineDesc& desc) override
	{
		auto pipeline = std::make_unique<GLPipeline>(desc);
		if (!pipeline->Create())
			return nullptr;
		return pipeline;
	}

	std::unique_ptr<CommandList> CreateCommandList() override
	{
		return std::make_unique<GLCommandList>();
	}

	void Submit(CommandList& commandList) override
	{
		(void)commandList;
	}

	void WaitIdle() override
	{
		glFinish();
	}

	bool ReadTexture(Texture& texture, void* outData, size_t outSize) override
	{
		GLTexture& glTexture = static_cast<GLTexture&>(texture);
		const TextureDesc& desc = glTexture.GetDesc();
		if (desc.format != Format::R8G8B8A8_UNorm || outData == nullptr)
			return false;
		if (outSize < static_cast<size_t>(desc.width) * desc.height * 4u)
			return false;

		GLuint framebuffer = 0;
		glGenFramebuffers(1, &framebuffer);
		glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glTexture.GetId(), 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glDeleteFramebuffers(1, &framebuffer);
			return false;
		}

		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, static_cast<GLsizei>(desc.width), static_cast<GLsizei>(desc.height), GL_RGBA, GL_UNSIGNED_BYTE, outData);

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDeleteFramebuffers(1, &framebuffer);
		return true;
	}

private:
	std::string m_deviceName;
	std::string m_apiVersion;
	int m_maxTextureSize = 0;
};

} // namespace

std::unique_ptr<Device> CreateOpenGLDevice()
{
	return std::make_unique<OpenGLDevice>();
}

} // namespace bones::rhi


#endif // BONES_RHI_NIM

#endif // __PS3__
