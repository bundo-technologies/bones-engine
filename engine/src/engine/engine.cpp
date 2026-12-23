// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "engine.h"

#if defined(EDITOR)
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#endif

#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
#include <csignal>
#endif

#include <engine/debug/memory_info.h>

// Editor
#if defined(EDITOR)
#include <imgui/imgui_impl_sdl3.h>
#include <glad/gl.h>

#include <editor/ui/menus/basic/game_menu.h>
#include <editor/plugin/plugin_manager.h>
#include <editor/file_handler/file_handler.h>
#include <editor/compilation/compiler.h>
#include <editor/editor.h>
#include <editor/ui/editor_ui.h>
#include <editor/rendering/gizmo.h>
#if defined(BONES_QT)
#include <editor_qt/qt_editor.h>
#endif
#endif

#include <engine/cpu.h>

// Settings
#include "engine_settings.h"

// Renderers
#include <engine/graphics/camera.h>
#include <engine/graphics/graphics.h>
#include <engine/graphics/renderer/renderer_opengl.h>
#include <engine/graphics/renderer/renderer_rsx.h>
#if defined(BONES_VULKAN)
#include <engine/graphics/renderer/renderer_vulkan_scene.h>
#endif
#include <engine/ui/window.h>

// Audio
#include <engine/audio/audio_manager.h>

// Network
#include <engine/network/network.h>

// Gameplay
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/game_elements/transform.h>
#include <engine/scene_management/scene_manager.h>

// Smoke test scene content
#if defined(EDITOR)
#include <engine/graphics/3d_graphics/mesh_manager.h>
#include <engine/graphics/3d_graphics/mesh_renderer.h>
#endif

// Game core
#include "game_interface.h"

// Class registry
#include <engine/class_registry/class_registry.h>

// Files & Assets
#include <engine/file_system/file_system.h>
#include <engine/asset_management/asset_manager.h>
#include <engine/asset_management/project_manager.h>
#include <engine/file_system/async_file_loading.h>

// Debug, Tests & Profiling
#include <engine/debug/debug.h>
#include <engine/debug/performance.h>
#if defined(DEBUG) && defined(EDITOR)
#include <unit_tests/unit_test_manager.h>
#endif
#include <engine/tools/profiler_benchmark.h>
#include <engine/tools/scope_benchmark.h>
#include <engine/debug/stack_debug_object.h>
#include <engine/debug/crash_handler.h>

// Window
#include <engine/ui/window.h>

// Inputs
#include <engine/inputs/input_system.h>

// Graphics
#include <engine/graphics/graphics.h>
#include <engine/graphics/2d_graphics/sprite_manager.h>
#include <engine/graphics/frame_limiter/frame_limiter.h>
#include <engine/ui/screen.h>

// Time
#include <engine/time/time.h>
#include <engine/time/date_time.h>

// Physics
#include <engine/physics/physics_manager.h>

std::unique_ptr<Renderer> Engine::s_renderer = nullptr;
bool Engine::s_canUpdateAudio = false;
bool Engine::s_isRunning = true;
bool Engine::s_isInitialized = false;
EngineArgs Engine::s_engineArgs;
int Engine::frameToSkip = 4;
int Engine::s_smokeFrames = 0;
bool Engine::s_smokeSceneDrawn = false;

std::unique_ptr<GameInterface> Engine::s_game = nullptr;
Event<>* Engine::s_onWindowFocusEvent = new Event<>();
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
std::thread::id Engine::threadId;
#endif

#if defined(BONES_AUDIO_NIM) || defined(BONES_RHI_NIM)
// Entry point of the Nim runtime linked from the bones_* modules.
extern "C" void NimMain();
#endif

#if defined(EDITOR)
namespace
{
	// Last luminance measured by the OpenGL smoke check, printed for comparison
	// with the Vulkan one. -1 means the GL check did not run.
	double s_lastSceneSmokeLuminance = -1.0;
	// The cube created by SetupSmokeCube, reused by the Vulkan smoke renderer.
	// Non-owning: the scene keeps it alive during the smoke run.
	GameObject* s_smokeCube = nullptr;
	// Non-zero when a smoke test failed and the process must exit with an error.
	int s_smokeExitCode = 0;

	/**
	 * @brief Check that the scene camera contains more than its clear colour.
	 *
	 * The smoke project has a lit cube in front of the editor camera, so a flat
	 * frame means the mesh upload or the camera render target broke.
	 */
	bool ValidateSceneSmokeFrame()
	{
		if (Graphics::GetDrawablesCount() == 0)
		{
			Debug::PrintError("-------- Scene smoke test failed: there is no drawable in the scene --------", true);
			return false;
		}

		bool checkedCamera = false;
		for (const std::weak_ptr<Camera>& weakCamera : Graphics::cameras)
		{
			const std::shared_ptr<Camera> camera = weakCamera.lock();
			if (!camera || !camera->IsEnabled())
				continue;

			const int width = camera->GetWidth();
			const int height = camera->GetHeight();
			if (width <= 2 || height <= 2)
				continue;

			const std::unique_ptr<uint8_t[]> pixels = camera->GetRawFrameBuffer();
			if (!pixels)
				continue;

			checkedCamera = true;

			const size_t corner = (static_cast<size_t>(2) * width + 2) * 3;
			int maxDifference = 0;
			for (int y = height / 4; y < (height * 3) / 4; y += 8)
			{
				for (int x = width / 4; x < (width * 3) / 4; x += 8)
				{
					const size_t pixel = (static_cast<size_t>(y) * width + x) * 3;
					const int difference =
						std::abs(static_cast<int>(pixels[pixel + 0]) - static_cast<int>(pixels[corner + 0])) +
						std::abs(static_cast<int>(pixels[pixel + 1]) - static_cast<int>(pixels[corner + 1])) +
						std::abs(static_cast<int>(pixels[pixel + 2]) - static_cast<int>(pixels[corner + 2]));
					maxDifference = std::max(maxDifference, difference);
				}
			}

			if (maxDifference >= 24)
			{
				// A black cube also differs from the clear colour: check that the
				// centre of the frame is lit and not blown out.
				double sumR = 0.0;
				double sumG = 0.0;
				double sumB = 0.0;
				int sampleCount = 0;
				for (int y = height * 45 / 100; y < height * 55 / 100; y += 2)
				{
					for (int x = width * 45 / 100; x < width * 55 / 100; x += 2)
					{
						const size_t sample = (static_cast<size_t>(y) * width + x) * 3;
						sumR += pixels[sample + 0];
						sumG += pixels[sample + 1];
						sumB += pixels[sample + 2];
						sampleCount++;
					}
				}

				const double averageR = sumR / sampleCount;
				const double averageG = sumG / sampleCount;
				const double averageB = sumB / sampleCount;
				const double luminance = 0.2126 * averageR + 0.7152 * averageG + 0.0722 * averageB;
				s_lastSceneSmokeLuminance = luminance;
				Debug::Print("-------- Scene smoke cube luminance: " + std::to_string(luminance) + " --------", true);
				if (luminance < 20.0)
				{
					Debug::PrintError("-------- Scene smoke test failed: the smoke cube is black --------", true);
					return false;
				}
				// The smoke cube is a bright white mesh on purpose: only reject a
				// completely saturated frame, not a legitimately lit one.
				if (luminance > 254.5)
				{
					Debug::PrintError("-------- Scene smoke test failed: the smoke cube is blown out --------", true);
					return false;
				}
				Debug::Print("-------- Scene smoke test mesh drawn --------", true);
				return true;
			}
		}

		if (!checkedCamera)
		{
			Debug::PrintError("-------- Scene smoke test failed: no camera frame was readable --------", true);
		}
		else
		{
			Debug::PrintError("-------- Scene smoke test failed: the smoke mesh was not drawn --------", true);
		}
		return false;
	}

	/**
	 * @brief Create the mesh used by the scene smoke test and the Qt demo.
	 *
	 * Must run after the start scene is loaded: loading a scene clears the
	 * renderer's drawable list, so a mesh created earlier is never drawn.
	 */
	bool SetupSmokeCube(const std::string& executableLocation)
	{
		const std::filesystem::path executablePath = std::filesystem::absolute(executableLocation);
		const std::filesystem::path smokeMeshPath = executablePath.parent_path() / "public_engine_assets/models/Cube.obj";
		const std::shared_ptr<MeshData> smokeMesh = MeshManager::LoadMesh(smokeMeshPath.string());
		if (!smokeMesh || smokeMesh->GetFileStatus() != FileStatus::FileStatus_Loaded)
		{
			Debug::PrintError("-------- Scene smoke test failed to load the smoke mesh --------", true);
			return false;
		}

		const std::shared_ptr<GameObject> smokeCube = CreateGameObjectEditor("Smoke Cube");
		s_smokeCube = smokeCube.get();
		const std::shared_ptr<MeshRenderer> smokeRenderer = smokeCube->AddComponent<MeshRenderer>();
		if (!smokeRenderer)
		{
			Debug::PrintError("-------- Scene smoke test could not create the smoke mesh renderer --------", true);
			return false;
		}
		smokeRenderer->SetMeshData(smokeMesh);
		if (smokeRenderer->GetMaterials().empty() || !AssetManager::standardMaterial)
		{
			Debug::PrintError("-------- Scene smoke test has no material for the smoke mesh --------", true);
			return false;
		}
		smokeRenderer->SetMaterial(AssetManager::standardMaterial, 0);

		// The Qt viewport displays the editor camera, so put the cube in front of it.
		for (const std::weak_ptr<Camera>& weakCamera : Graphics::cameras)
		{
			const std::shared_ptr<Camera> camera = weakCamera.lock();
			if (camera && camera->IsEditorCamera() && camera->IsEnabled())
			{
				const std::shared_ptr<Transform> cameraTransform = camera->GetTransform();
				smokeCube->GetTransform()->SetPosition(cameraTransform->GetPosition() + cameraTransform->GetForward() * 5.0f);
				smokeCube->GetTransform()->SetLocalEulerAngles(Vector3(25.0f, 35.0f, 0.0f));
				break;
			}
		}

		Debug::Print("-------- Scene smoke test mesh loaded --------", true);
		return true;
	}

	/**
	 * @brief Draw the smoke scene offscreen with Vulkan and validate its centre.
	 *
	 * Uses the same cube, editor camera, sun and ambient light as the OpenGL
	 * smoke check, through the standard {vulkan} shader blobs.
	 */
	bool ValidateVulkanSceneSmoke()
	{
#if defined(BONES_VULKAN)
		if (!s_smokeCube)
		{
			Debug::PrintError("-------- Vulkan smoke test failed: no smoke cube --------", true);
			return false;
		}

		const std::shared_ptr<MeshRenderer> meshRenderer = s_smokeCube->GetComponent<MeshRenderer>();
		if (!meshRenderer || !meshRenderer->GetMeshData())
		{
			Debug::PrintError("-------- Vulkan smoke test failed: no smoke mesh --------", true);
			return false;
		}

		std::shared_ptr<Camera> camera;
		for (const std::weak_ptr<Camera>& weakCamera : Graphics::cameras)
		{
			const std::shared_ptr<Camera> candidate = weakCamera.lock();
			if (candidate && candidate->IsEditorCamera() && candidate->IsEnabled())
			{
				camera = candidate;
				break;
			}
		}
		if (!camera)
		{
			Debug::PrintError("-------- Vulkan smoke test failed: no editor camera --------", true);
			return false;
		}

		const int width = camera->GetWidth() > 2 ? camera->GetWidth() : 320;
		const int height = camera->GetHeight() > 2 ? camera->GetHeight() : 240;

		VulkanSceneRenderer renderer;
		std::string errorOut;
		if (!renderer.Initialize(width, height, errorOut))
		{
			Debug::PrintError("-------- Vulkan smoke test failed: " + errorOut + " --------", true);
			return false;
		}
		if (!renderer.DrawScene({ meshRenderer.get() }, *camera, errorOut))
		{
			Debug::PrintError("-------- Vulkan smoke test failed: " + errorOut + " --------", true);
			return false;
		}

		std::vector<unsigned char> pixels;
		if (!renderer.Readback(pixels, errorOut))
		{
			Debug::PrintError("-------- Vulkan smoke test failed: " + errorOut + " --------", true);
			return false;
		}

		const double luminance = VulkanSceneRenderer::ComputeCenterLuminance(pixels, width, height);
		Debug::Print("-------- Vulkan smoke cube luminance: " + std::to_string(luminance) + " --------", true);
		if (s_lastSceneSmokeLuminance >= 0.0)
		{
			Debug::Print("-------- Smoke cube luminance GL vs Vulkan: "
				+ std::to_string(s_lastSceneSmokeLuminance) + " vs " + std::to_string(luminance) + " --------", true);
		}

		if (luminance < 20.0)
		{
			Debug::PrintError("-------- Vulkan smoke test failed: the smoke cube is black --------", true);
			return false;
		}
		if (luminance > 254.5)
		{
			Debug::PrintError("-------- Vulkan smoke test failed: the smoke cube is blown out --------", true);
			return false;
		}

		Debug::Print("-------- Vulkan smoke test mesh drawn --------", true);
		return true;
#else
		Debug::PrintError("-------- Vulkan smoke test needs a Vulkan build --------", true);
		return false;
#endif
	}
}
#endif

int Engine::Init(int argc, char* argv[])
{
#if defined(BONES_AUDIO_NIM) || defined(BONES_RHI_NIM)
	// bones_audio and bones_rhi are linked as one Nim static library: its
	// runtime has to be initialized once before any exported function is
	// used (globals, type descriptors and the allocator depend on it).
	{
		static bool nimRuntimeInitialized = false;
		if (!nimRuntimeInitialized)
		{
			NimMain();
			nimRuntimeInitialized = true;
		}
	}
#endif

#if defined(_WIN32) || defined(_WIN64)
	signal(SIGBREAK, Engine::OnCloseSignal);
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	threadId = std::this_thread::get_id();
#endif

	//  Init random
	srand(static_cast<unsigned int>(time(nullptr)));

	ParseEngineArguments(argc, argv);

	// Setup game console CPU speed
	SetMaxCpuSpeed();

	//------------------------------------------ Init File System
	const int fileSystemInitResult = FileSystem::InitFileSystem();
	if (fileSystemInitResult != 0)
	{
		return -1;
	}

#if defined(EDITOR)
	EngineSettings::LoadEngineSettings();
	EngineSettings::SaveEngineSettings();
#endif

	//------------------------------------------ Init Debug
	const int debugInitResult = Debug::Init();
	if (debugInitResult != 0)
	{
		Debug::PrintWarning("-------- Debug init error code: " + std::to_string(debugInitResult) + " --------", true);
		// Not a critical module, do not stop the engine
	}

	MemoryInfo::Init();
	CrashHandler::Init();

#if defined(DEBUG)
	Debug::Print("-------- Build date: " + std::string(__DATE__) + " " + std::string(__TIME__) + " --------");
#if defined(EDITOR)
	Debug::PrintWarning("-------- The editor is running in debug mode --------", true);
#else
	Debug::PrintWarning("-------- The game is running in debug mode --------", true);
#endif
#endif

	ClassRegistry::RegisterEngineComponents();
	ClassRegistry::RegisterEngineFileClasses();

	/* Initialize libraries */
	NetworkManager::Init();

	Performance::Init();

	//------------------------------------------ Init renderer
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	s_renderer = std::make_unique<RendererOpengl>();
#elif defined(__PS3__)
	s_renderer = std::make_unique<RendererRSX>();
#else
#error "No renderer defined for this platform" 
#endif

	if (s_renderer)
	{
		const int rendererInitResult = s_renderer->Init();
		if (rendererInitResult != 0)
		{
			Debug::PrintError("-------- Renderer init error code: " + std::to_string(rendererInitResult) + " --------", true);
			return -1;
		}
	}
	else
	{
		Debug::PrintError("-------- No Renderer created --------", true);
	}

	//------------------------------------------ Init Window
	const int windowInitResult = Window::Init();
	if (windowInitResult != 0)
	{
		Debug::PrintError("-------- Window init error code: " + std::to_string(windowInitResult) + " --------", true);
		return -1;
	}
	if (s_renderer)
	{
		s_renderer->Setup();
	}

	//------------------------------------------ Init other things
	InputSystem::Init();
	ProjectManager::Init();
	Graphics::Init();
	AssetManager::Init();
	if (AudioManager::Init() != 0)
	{
		Debug::PrintError("-------- Audio manager init error --------", true);
		return -1;
	}

	Time::Init();
	PhysicsManager::Init();

	//  Init Editor
#if defined(EDITOR)
#if defined(_WIN32) || defined(_WIN64)
	PluginManager::Init();
#endif
	Gizmo::Init();
#if defined(BONES_QT)
	// The Qt shell is created by Window::Init; ImGui is not initialized in
	// that build.
	const int editorUiInitResult = 0;
#else
	const int editorUiInitResult = EditorUI::Init();
#endif
	if (editorUiInitResult != 0)
	{
		Debug::PrintError("-------- Editor UI init error code: " + std::to_string(editorUiInitResult) + " --------", true);
		return -1;
	}
	Editor::Init();
	Compiler::Init();
#endif

	s_isInitialized = true;
	Debug::Print("-------- Engine fully initiated --------\n", true);

#if defined(DEBUG) && defined(EDITOR)
	const bool unitTestsPassed = UnitTestManager::StartAllTests();
	if (s_engineArgs.unitTests)
	{
		if (!unitTestsPassed)
		{
			Debug::PrintError("-------- Unit tests failed --------", true);
			return -1;
		}
		Debug::Print("-------- Unit tests passed, exiting --------", true);
		s_isRunning = false;
		return 0;
	}
	if (s_engineArgs.sceneSmoke && !unitTestsPassed)
	{
		Debug::PrintError("-------- Unit tests failed, stopping the scene smoke test --------", true);
		return -1;
	}
#else
	if (s_engineArgs.unitTests)
	{
		Debug::PrintError("-------- Unit tests are only available in a Debug editor build --------", true);
		return -1;
	}
#endif

#if defined(EDITOR)
	if (s_engineArgs.sceneSmoke || s_engineArgs.vulkanSmoke || s_engineArgs.qtDemo)
	{
		s_smokeFrames = 0;
		s_smokeSceneDrawn = false;

		const std::filesystem::path smokeFolder = std::filesystem::temp_directory_path() / "bones_scene_smoke";
		std::error_code errorCode;
		std::filesystem::remove_all(smokeFolder, errorCode);
		if (!errorCode)
			std::filesystem::create_directories(smokeFolder, errorCode);
		if (errorCode)
		{
			Debug::PrintError("-------- Scene smoke test failed to prepare the project folder --------", true);
			return -1;
		}

		// The smoke test creates a project from the default assets and loads its
		// start scene, then exits after a few frames. Do not start a game build.
		const bool compileWhenOpeningProject = EngineSettings::values.compileWhenOpeningProject;
		EngineSettings::values.compileWhenOpeningProject = false;
		const bool projectCreated = ProjectManager::CreateProject("Project", smokeFolder.string() + "/");
		EngineSettings::values.compileWhenOpeningProject = compileWhenOpeningProject;

		if (!projectCreated)
		{
			Debug::PrintError("-------- Scene smoke test failed to create the project --------", true);
			std::error_code cleanupError;
			std::filesystem::remove_all(smokeFolder, cleanupError);
			return -1;
		}

		Debug::Print("-------- Scene smoke test project loaded --------", true);

		// The smoke mesh is created once the start scene is loaded (see
		// SetupSmokeCube): loading a scene clears the renderer's drawable list.
	}
#endif

	return 0;
}

bool Engine::IsCalledFromMainThread()
{
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	return std::this_thread::get_id() == threadId;
#else
	return true;
#endif
}

void Engine::CheckEvents()
{
	SCOPED_PROFILER("Engine::CheckEvents", scopeBenchmark);
	int focusCount = 0;
#if defined(BONES_QT)
	// Let Qt dispatch keyboard, mouse and window events. SDL is only used for
	// gamepads in the Qt editor.
	QtEditor::PollEvents();
	InputSystem::UpdateControllers();
	return;
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)

	InputSystem::UpdateControllers();

	// Check SDL event
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
#if defined(EDITOR)
		ImGui_ImplSDL3_ProcessEvent(&event);
#endif
		InputSystem::Read(event);

		switch (event.type)
		{
		case SDL_EVENT_QUIT:
			// Sent by SDL when the process receives SIGINT/SIGTERM, or by the OS on shutdown.
			if (ProjectManager::GetProjectState() != ProjectState::Loading)
			{
				Quit();
				if (!s_isRunning)
				{
					return;
				}
			}
			break;

		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			if (event.window.windowID == SDL_GetWindowID(Window::s_window) && ProjectManager::GetProjectState() != ProjectState::Loading)
			{
				Quit();
				if (!s_isRunning)
				{
					return;
				}
			}
			break;

#if defined(EDITOR)
		case (SDL_EVENT_DROP_COMPLETE):
		{
			if (ProjectManager::IsProjectLoaded())
			{
				Editor::OnDragAndDropFileFinished();
			}
			break;
		}

		case (SDL_EVENT_DROP_FILE):
		{
			if (ProjectManager::IsProjectLoaded())
			{
				const char* dropped_filedir = event.drop.data;
				Editor::AddDragAndDrop(dropped_filedir);
				//SDL_free(dropped_filedir); // Free dropped_filedir memory // FIXME TODO memory leak here! Crash if used since updated to SDL3
			}
			break;
		}
#endif

		case SDL_EVENT_WINDOW_FOCUS_GAINED:
			focusCount++;
			break;
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			focusCount--;
			break;

		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
			if (event.window.windowID == SDL_GetWindowID(Window::s_window))
			{
				Window::SetResolution(event.window.data1, event.window.data2);
			}
			break;

		default:
			break;
		}
	}

	if (focusCount == 1 && IsRunning(true))
	{
#if defined(EDITOR)
		if (!EditorUI::IsEditingElement())
#endif
			s_onWindowFocusEvent->Trigger();
	}
#endif
}

void Engine::Loop()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	Debug::Print("-------- Initiating game --------", true);

	// Load the game if the executable is not the Editor
#if !defined(EDITOR)
#if defined(__PS3__)
	const ProjectLoadingErrors projectLoaded = ProjectManager::LoadProject("");
#else
	const ProjectLoadingErrors projectLoaded = ProjectManager::LoadProject("./");
#endif
	if (projectLoaded != ProjectLoadingErrors::Success)
	{
		Debug::Print("-------- Failed to load the game -------- Error code: " + std::to_string(static_cast<int>(projectLoaded)), true);
		return;
	}
#endif
	Time::Reset();
	s_canUpdateAudio = true;
	while (s_isRunning)
	{
		{
			SCOPED_PROFILER("Engine::Loop", scopeBenchmark);

#if defined(BONES_QT)
			// Qt may have made another widget's context current.
			QtEditor::MakeCurrent();
#endif

			// Update time, inputs and network
			Time::UpdateTime();
			AudioManager::Update();
			InputSystem::ClearInputs();
			NetworkManager::Update();
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
			Engine::CheckEvents();
#else
			InputSystem::Read();
#endif
			s_canUpdateAudio = false;

			if (frameToSkip > 0)
			{
				frameToSkip--;
			}
#if defined(EDITOR)
			AsyncFileLoading::FinishThreadedFileLoading();

			Editor::Update();

			// Block game input if no game menu is focused
			InputSystem::s_blockGameInput = true;
			const std::vector<std::shared_ptr<GameMenu>> gameMenus = Editor::GetMenus<GameMenu>();
			for (const std::shared_ptr<GameMenu>& gameMenu : gameMenus)
			{
				if (gameMenu->IsFocused())
				{
					InputSystem::s_blockGameInput = false;
				}
			}
#endif

			if (ProjectManager::GetProjectState() == ProjectState::Loaded)
			{
				AssetManager::RemoveUnusedFiles();
				// Skip some frames to stabilize delta time
				if (GameplayManager::GetGameState() == GameState::Playing && frameToSkip == 0)
				{
#if defined(EDITOR)
					// Collision events call the game's code, catch errors to prevent the editor to crash
					const bool physicsTryResult = CrashHandler::CallInTry(PhysicsManager::Update);
					if (physicsTryResult)
					{
						Debug::PrintError("Error in game's code during a collision event! Stopping the game...");
						GameplayManager::SetGameState(GameState::Stopped, true);
					}
#else
					PhysicsManager::Update();
#endif
				}

				// Update all components
#if defined(EDITOR)
					// Catch game's code error to prevent the editor to crash
				const bool tryResult = CrashHandler::CallInTry(GameplayManager::UpdateComponents);
				if (tryResult)
				{
					std::string lastComponentMessage = "Error in game's code! Stopping the game...\n";
					const std::shared_ptr<Component> lastComponent = GameplayManager::GetLastUpdatedComponent().lock();
					if (lastComponent)
					{
						lastComponentMessage += "Component name: " + lastComponent->GetComponentName();
						if (lastComponent->GetGameObjectRaw())
						{
							lastComponentMessage += "\nThis component was on the gameobject: " + lastComponent->GetGameObjectRaw()->GetName();
						}
					}
					Debug::PrintError(lastComponentMessage);

					GameplayManager::SetGameState(GameState::Stopped, true);
				}
#else
				GameplayManager::UpdateComponents();
#endif

				// Remove all destroyed gameobjects and components
				GameplayManager::RemoveDestroyedGameObjects();
				GameplayManager::RemoveDestroyedComponents();

				s_canUpdateAudio = true;

				// Draw
#if defined(BONES_QT)
				QtEditor::Update();
#endif
				Graphics::Draw();

				if (!Screen::nextScreenshotFileName.empty())
				{
					Screen::MakeScreenshotInternal(Screen::nextScreenshotFileName);
				}

				/*if (InputSystem::GetKey(KeyCode::LTRIGGER1) && InputSystem::GetKeyDown(KeyCode::RTRIGGER1))
				{
					Screen::MakeScreenshot("screenshot");
				}*/
			}
			else
			{
#if defined(EDITOR)
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				s_renderer->Clear(ClearMode::Color_Depth);

				// Limit frame rate to reduce CPU and GPU usage in the editor start page
				if (Time::GetUnscaledDeltaTime() < 1 / 60.0f)
				{
					SDL_Delay(static_cast<uint32_t>((1 / 60.0f - Time::GetUnscaledDeltaTime()) * 1000));
				}
#endif
			}

			if (SceneManager::s_nextSceneToLoad != nullptr)
			{
				SceneManager::LoadSceneInternal(SceneManager::s_nextSceneToLoad, SceneManager::DialogMode::NoDialog);
				frameToSkip = 4;
			}

#if defined(EDITOR)
			if (s_engineArgs.sceneSmoke || s_engineArgs.vulkanSmoke || s_engineArgs.qtDemo)
			{
				if (!s_smokeSceneDrawn)
				{
					const std::shared_ptr<Scene>& openedScene = SceneManager::GetOpenedScene();
					if (ProjectManager::GetProjectState() == ProjectState::Loaded && openedScene && openedScene == ProjectManager::GetStartScene())
					{
						// The scene load above cleared the drawable list: create the smoke
						// mesh only now. s_smokeSceneDrawn keeps this block single-shot.
						if (!SetupSmokeCube(s_engineArgs.executableLocation))
						{
							s_isRunning = false;
						}
						else
						{
							Graphics::Draw();
							s_smokeSceneDrawn = true;
							s_smokeFrames = 0;
							Debug::Print(s_engineArgs.sceneSmoke || s_engineArgs.vulkanSmoke
								? "-------- Scene smoke test scene drawn --------"
								: "-------- Qt demo scene drawn --------", true);

							bool sceneValid = true;
							if (s_engineArgs.sceneSmoke || s_engineArgs.vulkanSmoke)
							{
								sceneValid = ValidateSceneSmokeFrame();
							}

							if (s_engineArgs.vulkanSmoke)
							{
								// The Vulkan result is authoritative for --vulkan-smoke;
								// the GL luminance above is kept for comparison.
								if (ValidateVulkanSceneSmoke())
								{
									Debug::Print("-------- Vulkan smoke test passed --------", true);
								}
								else
								{
									s_smokeExitCode = 1;
								}
								s_isRunning = false;
							}
							else if (!sceneValid)
							{
								s_isRunning = false;
							}
						}
					}
					else if (++s_smokeFrames > 600)
					{
						Debug::PrintError("-------- Scene smoke test failed: the project start scene did not load --------", true);
						s_isRunning = false;
					}
				}
				else if (s_engineArgs.sceneSmoke && ++s_smokeFrames >= 3)
				{
					Debug::Print("-------- Scene smoke test passed --------", true);
					s_isRunning = false;
				}
			}
#endif

			InputSystem::s_blockGameInput = false;
			FrameLimiter::Wait();
		}

		Performance::CheckIfSavingIsNeeded();

#if defined(EDITOR) && !defined(BONES_QT)
		Editor::Draw();
#endif
		Debug::SendProfilerDataToServer();
		Window::UpdateScreen();
		Performance::Update();
	}

#if defined(EDITOR)
	if (s_smokeExitCode != 0)
	{
		// A smoke test can fail after the engine is already running; exit with a
		// non-zero code so the CI step sees it. Stop first to release resources.
		Stop();
		std::exit(s_smokeExitCode);
	}
#endif
}

void Engine::Stop()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	if (!s_isInitialized)
		return;

	s_isRunning = true;
#if defined(EDITOR) && !defined(BONES_QT)
	ImGui::SaveIniSettingsToDisk("imgui.ini");
#endif

	s_isInitialized = false;

	GameplayManager::Stop();
	SceneManager::ClearScene();
	s_game.reset();
	ProjectManager::UnloadProject();

	SpriteManager::Close();
	PhysicsManager::Stop();

#if defined(EDITOR)
	// Menus may still hold references to scene objects and assets.
	Editor::Stop();
#endif

	// Release the remaining GL resources (default textures, shaders, materials)
	// while the context and the renderer are still alive. Doing this after
	// QtEditor::Stop()/s_renderer->Stop() deleted the context would run
	// glDelete* calls with no current context.
	AssetManager::Clear();

	Graphics::Stop();
	if (s_renderer)
	{
		s_renderer->Stop();
		s_renderer.reset();
	}

#if defined(EDITOR) && (defined(_WIN32) || defined(_WIN64))
	// Unload the plugin libraries only after their objects were released.
	PluginManager::Stop();
#endif
#if defined(BONES_QT)
	// Destroys the Qt widgets and their OpenGL context: keep this last.
	QtEditor::Stop();
#endif

	s_isRunning = false;
	AudioManager::Stop();
	NetworkManager::Stop();

#if defined(EDITOR)
	if (s_engineArgs.sceneSmoke || s_engineArgs.vulkanSmoke)
	{
		std::error_code errorCode;
		std::filesystem::remove_all(std::filesystem::temp_directory_path() / "bones_scene_smoke", errorCode);
	}
#endif
}

void Engine::Quit()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	Debug::Print("-------- Quitting the game --------", true);

#if defined(EDITOR) && !defined(BONES_QT)
	if (s_isRunning)
	{
		const bool cancelQuit = SceneManager::OnQuit(SceneManager::DialogMode::ShowDialog);
		s_isRunning = cancelQuit;
	}
#else
	s_isRunning = false;
#endif
}

void Engine::ParseEngineArguments(int argc, char* argv[])
{
	for (size_t i = 0; i < argc; i++)
	{
		const std::string param = argv[i];
		if (i == 0)
		{
			s_engineArgs.executableLocation = param;
			continue;
		}
		if (param == "--scene-smoke")
		{
			s_engineArgs.sceneSmoke = true;
			continue;
		}
		if (param == "--vulkan-smoke")
		{
			s_engineArgs.vulkanSmoke = true;
			continue;
		}
		if (param == "--vulkan-viewport")
		{
			s_engineArgs.vulkanViewport = true;
			continue;
		}
		if (param == "--qt-demo")
		{
			s_engineArgs.qtDemo = true;
			continue;
		}
		if (param == "--unit-tests")
		{
			s_engineArgs.unitTests = true;
			continue;
		}
		const size_t equalsIndex = param.find("=");
		if (equalsIndex != std::string::npos)
		{
			std::string paramName = param.substr(0, equalsIndex);
			const size_t paramNameLength = paramName.length();
			for (size_t i = 0; i < paramNameLength; i++)
			{
				paramName[i] = tolower(paramName[i]);
			}

			const std::string value = param.substr(equalsIndex + 1);
			if (paramName == "dev_kit")
			{
				if (value == "1")
				{
					s_engineArgs.runningOnDevKit = true;
					Debug::Print("-------- Running on dev kit --------", true);
				}
				else
				{
					s_engineArgs.runningOnDevKit = false;
				}
			}
		}
		else
		{
		}
	}
}

void Engine::OnCloseSignal([[maybe_unused]] int s)
{
	s_isRunning = false;
}