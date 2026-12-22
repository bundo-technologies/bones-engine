// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <memory>

#include <glm/mat4x4.hpp>

#include <engine/api.h>
#include <engine/component.h>
#include <engine/graphics/rhi/rhi.h>
#include <engine/math/vector3.h>
#include <engine/math/vector2.h>
#include <engine/math/vector2_int.h>
#include "camera_projection_type.h"

struct Plane
{
	glm::vec4 data;

	void Normalize() {
		float length = sqrt(data.x * data.x + data.y * data.y + data.z * data.z);
		data.x /= length;
		data.y /= length;
		data.z /= length;
		data.w /= length;
	}
};

struct Matrix4x4 {
	float m[16];

	static Matrix4x4 identity() {
		return { 1, 0, 0, 0,
				0, 1, 0, 0,
				0, 0, 1, 0,
				0, 0, 0, 1 };
	}
};

struct Frustum
{
	Plane planes[6];

	void ExtractPlanes(const float* projMatrix, const float* viewMatrix)
	{
		float clip[16];
		// Multiply the projection matrix by the view matrix to get the clipping matrix
		for (int i = 0; i < 4; ++i) 
		{
			for (int j = 0; j < 4; ++j) 
			{
				clip[i * 4 + j] = viewMatrix[i * 4 + 0] * projMatrix[0 * 4 + j] +
					viewMatrix[i * 4 + 1] * projMatrix[1 * 4 + j] +
					viewMatrix[i * 4 + 2] * projMatrix[2 * 4 + j] +
					viewMatrix[i * 4 + 3] * projMatrix[3 * 4 + j];
			}
		}

		// Extract the right plane
		planes[0].data.x = clip[3] - clip[0];
		planes[0].data.y = clip[7] - clip[4];
		planes[0].data.z = clip[11] - clip[8];
		planes[0].data.w = clip[15] - clip[12];
		planes[0].Normalize();

		// Extract the left plane
		planes[1].data.x = clip[3] + clip[0];
		planes[1].data.y = clip[7] + clip[4];
		planes[1].data.z = clip[11] + clip[8];
		planes[1].data.w = clip[15] + clip[12];
		planes[1].Normalize();

		// Extract the bottom plane
		planes[2].data.x = clip[3] + clip[1];
		planes[2].data.y = clip[7] + clip[5];
		planes[2].data.z = clip[11] + clip[9];
		planes[2].data.w = clip[15] + clip[13];
		planes[2].Normalize();

		// Extract the top plane
		planes[3].data.x = clip[3] - clip[1];
		planes[3].data.y = clip[7] - clip[5];
		planes[3].data.z = clip[11] - clip[9];
		planes[3].data.w = clip[15] - clip[13];
		planes[3].Normalize();

		// Extract the far plane
		planes[4].data.x = clip[3] - clip[2];
		planes[4].data.y = clip[7] - clip[6];
		planes[4].data.z = clip[11] - clip[10];
		planes[4].data.w = clip[15] - clip[14];
		planes[4].Normalize();

		// Extract the near plane
		planes[5].data.x = clip[3] + clip[2];
		planes[5].data.y = clip[7] + clip[6];
		planes[5].data.z = clip[11] + clip[10];
		planes[5].data.w = clip[15] + clip[14];
		planes[5].Normalize();
	}
};

/**
* @brief Component for rendering the scene
*/
class API Camera : public Component
{
public:
	Camera();
	~Camera();

	/**
	* @brief Set field of view  (Perspective mode)
	* @param Field of view angle (in degrees)
	*/
	void SetFov(const float fov);

	/**
	* @brief Get field of view in degrees
	*/
	[[nodiscard]] float GetFov() const;

	/**
	* @brief Set projection size (Orthographic mode)
	* @param value Projection size
	*/
	void SetProjectionSize(const float value);

	/**
	* @brief Get projection size
	*/
	[[nodiscard]] float GetProjectionSize() const
	{
		return m_projectionSize;
	}

	/**
	* @brief Set near clipping plane
	* @param value Near clipping plane
	*/
	void SetNearClippingPlane(float value);

	/**
	* @brief Get near clipping plane
	*/
	[[nodiscard]] float GetNearClippingPlane() const
	{
		return m_nearClippingPlane;
	}

	/**
	* @brief Set far clipping plane
	* @param value Far clipping plane
	*/
	void SetFarClippingPlane(float value);

	/**
	* @brief Get far clipping plane
	*/
	[[nodiscard]] float GetFarClippingPlane() const
	{
		return m_farClippingPlane;
	}

	/**
	* @brief Get 2D world position from pixel coordinate
	* @param x X pixel position
	* @param x Y pixel position
	*/
	[[nodiscard]] Vector2 ScreenTo2DWorld(int x, int y);

	/**
	* @brief Get 2D world position from mouse's position
	*/
	[[nodiscard]] Vector2 MouseTo2DWorld();

	/**
	* @brief Set projection type
	* @param type Projection type
	*/
	void SetProjectionType(const ProjectionType type);

	/**
	* @brief Get projection matrix
	*/
	[[nodiscard]] const glm::mat4& GetProjection() const
	{
		return m_projection;
	}

	/**
	* @brief Get projection type
	*/
	[[nodiscard]] ProjectionType GetProjectionType() const
	{
		return m_projectionType;
	}

	/**
	* @brief Get mouse normalized ray direction
	*/
	[[nodiscard]] Vector3 GetMouseRay();

	/**
	* @brief Get the normalized ray direction for a screen position
	* @param screenX X position in the camera's pixel space (top-left origin)
	* @param screenY Y position in the camera's pixel space (top-left origin)
	* @return The normalized direction, or a zero vector if it cannot be computed
	*/
	[[nodiscard]] Vector3 GetScreenRayDirection(float screenX, float screenY);

	/**
	* @brief Get view width in pixel
	*/
	[[nodiscard]] int GetWidth() const
	{
		return m_width;
	}

	/**
	* @brief Get view height in pixel
	*/
	[[nodiscard]] int GetHeight() const
	{
		return m_height;
	}

	/**
	* @brief Get view aspect ratio
	*/
	[[nodiscard]] float GetAspectRatio() const
	{
		return m_aspect;
	}

	/**
	* @brief True when this camera belongs to the editor viewport.
	*/
	[[nodiscard]] bool IsEditorCamera() const
	{
		return m_isEditor;
	}

	/**
	* @brief Get if the camera is using multisampling (Windows Only)
	*/
	[[nodiscard]] bool GetUseMultisampling() const
	{
		return m_useMultisampling;
	}

	/**
	* @brief Set if the camera is using multisampling (Windows Only)
	* @param useMultisampling True to enable Multisampling
	*/
	void SetUseMultisampling(bool useMultisampling)
	{
		m_useMultisampling = useMultisampling;
	}

	/**
	* @brief Get a copy of the frame buffer
	* @brief Heavy operation, use with caution
	*/
	[[nodiscard]] std::unique_ptr<uint8_t[]> GetRawFrameBuffer();

#if defined(BONES_QT)
	/**
	* @brief [Qt editor] Backend draw framebuffer (multisampled when MSAA is on).
	*
	* Use GetResolveFrameBufferId() to blit the frame to a widget.
	*/
	[[nodiscard]] unsigned int GetFrameBufferId() const
	{
		return m_renderTarget ? static_cast<unsigned int>(m_renderTarget->GetNativeHandle()) : 0u;
	}

	/**
	* @brief [Qt editor] Framebuffer containing the resolved (single-sample) frame.
	*
	* Use this one to blit the frame to the widget. The MSAA framebuffer from
	* GetFrameBufferId() can only be resolved when the source and destination
	* rectangles have the same size and format, while this one is
	* single-sampled and can be scaled. It falls back to the draw framebuffer
	* when the target is not multisampled.
	*/
	[[nodiscard]] unsigned int GetResolveFrameBufferId() const
	{
		if (!m_renderTarget)
			return 0u;
		const uintptr_t resolveHandle = m_renderTarget->GetResolveNativeHandle();
		return static_cast<unsigned int>(resolveHandle != 0 ? resolveHandle : m_renderTarget->GetNativeHandle());
	}
#endif

protected:
	friend class SceneMenu;
	friend class GameMenu;
	friend class Shader;
#if defined(BONES_QT)
	friend class QtEditor;
#endif
	friend class ShaderOpenGL;
	friend class ShaderRSX;
	friend class RendererOpengl;
	friend class RendererRSX;
	friend class VulkanSceneRenderer;
	friend class Graphics;
	friend class SceneManager;
	friend class Window;
	friend class SpriteManager;
	friend class Transform;
	friend class TextManager;
	friend class ParticleSystem;
	friend class Material;
	friend class MeshRenderer;

	Frustum frustum;

	void RemoveReferences() override;
	void OnComponentAttached() override;

	void UpdateCameraTransformMatrix();

	ReflectiveData GetReflectiveData() override;
	void OnReflectionUpdated() override;
	void OnDrawGizmosSelected() override;
	void OnDrawGizmos() override;

	/**
	* @brief [Internal] Update projection matrix
	*/
	void UpdateProjection();

	void UpdateFrustum();

	void UpdateViewMatrix();
	void UpdateViewProjectionMatrix();

	/**
	* @brief [Internal] Get projection matrix without Clipping Planes values
	*/
	const glm::mat4& GetCanvasProjection() const
	{
		return m_canvasProjection;
	}

	/**
	* @brief [Internal] Change Frame buffer size in pixel
	* @param resolution The new resolution
	*/
	void ChangeFrameBufferSize(const Vector2Int& resolution);

	/**
	* @brief [Internal] Update FrameBuffer
	*/
	void UpdateFrameBuffer();

	/**
	* @brief [Internal] Release the render target owned by the frame buffer
	*/
	void ReleaseFrameBufferTextures();

	/**
	* @brief [Internal] Bind view frame buffer
	*/
	void BindFrameBuffer();

	// [Internal] Native texture used by the editor and frame readback.
	unsigned int m_secondFramebufferTexture = 0;

	std::unique_ptr<bones::rhi::RenderTarget> m_renderTarget;

	glm::mat4 m_projection;
	glm::mat4 m_canvasProjection;
	glm::mat4 m_cameraTransformMatrix;

	/**
	* @brief [Internal]
	*/
	void CopyMultiSampledFrameBuffer();

	int m_width, m_height;
	float m_aspect;
	float m_fov = 60.0f;		  // For 3D
	float m_projectionSize = 5; // For 2D
	float m_nearClippingPlane = 0.3f;
	float m_farClippingPlane = 1000;
	ProjectionType m_projectionType = ProjectionType::Perspective;

	bool m_needFrameBufferUpdate = true;

	bool m_useMultisampling = true;
	// [Internal]
	bool m_isProjectionDirty = true;
	// [Internal]
	bool m_lastMultisamplingValue = m_useMultisampling;
	// [Internal]
	bool m_isEditor = false;
	glm::mat4 viewMatrix;
	glm::mat4 m_viewProjectionMatrix;
	/**
	* [Internal] Get if the camera is for the editor
	*/
	bool IsEditor() const
	{
		return m_isEditor;
	}

	/**
	* [Internal] Set if the camera is for the editor
	*/
	void SetIsEditor(bool isEditor)
	{
		m_isEditor = isEditor;
	}
};