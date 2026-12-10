// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if defined(BONES_FLTK)

#include "editor_window.h"
#include "theme_bridge.h"

#include <algorithm>
#include <memory>
#include <string>

#if defined(__LINUX__)
#include <dlfcn.h>
#endif

// FLTK's X11 headers declare global `Window`, `Font` and `KeyCode` typedefs
// that clash with engine classes. Rename them for the FLTK includes only;
// these names are never used by the code below.
#define Window X11Window
#define Font X11Font
#define KeyCode X11KeyCode
#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Gl_Window.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/fl_draw.H>
#include <FL/fl_ask.H>
#undef KeyCode
#undef Font
#undef Window

#include <glad/gl.h>

#include <engine/engine.h>
#include <engine/debug/debug.h>
#include <engine/inputs/input_system.h>
#include <engine/ui/window.h>
#include <engine/graphics/camera.h>
#include <engine/graphics/graphics.h>
#include <engine/asset_management/project_manager.h>
#include <engine/scene_management/scene_manager.h>

class EditorViewport;

namespace
{
	constexpr int kMenuHeight = 30;
	constexpr int kViewportInset = 2;

	Fl_Double_Window* g_root = nullptr;
	EditorViewport* g_viewport = nullptr;
	Fl_Menu_Bar* g_menuBar = nullptr;
	void* g_dock = nullptr;
	int g_lastWidth = 0;
	int g_lastHeight = 0;

	[[nodiscard]] std::shared_ptr<Camera> FindEditorCamera()
	{
		for (const std::weak_ptr<Camera>& weakCamera : Graphics::cameras)
		{
			const std::shared_ptr<Camera> camera = weakCamera.lock();
			if (camera && camera->IsEditorCamera() && camera->IsEnabled())
			{
				return camera;
			}
		}

		return Graphics::usedCamera;
	}

	[[nodiscard]] std::shared_ptr<Camera> FindActiveCamera()
	{
		return FindEditorCamera();
	}

#if defined(__LINUX__)
	using GlxGetProcAddressProc = void* (*)(const unsigned char*);
	void* g_glLibrary = nullptr;
	bool g_glFunctionsLoaded = false;

	void LoadOpenGLFunctions()
	{
		if (g_glFunctionsLoaded)
		{
			return;
		}

		if (!g_glLibrary)
		{
			g_glLibrary = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
		}

		GlxGetProcAddressProc getProcAddress = nullptr;
		if (g_glLibrary)
		{
			getProcAddress = reinterpret_cast<GlxGetProcAddressProc>(dlsym(g_glLibrary, "glXGetProcAddressARB"));
		}
		if (!getProcAddress && g_glLibrary)
		{
			getProcAddress = reinterpret_cast<GlxGetProcAddressProc>(dlsym(g_glLibrary, "glXGetProcAddress"));
		}

		if (getProcAddress)
		{
			gladLoadGL(reinterpret_cast<GLADloadfunc>(getProcAddress));
			g_glFunctionsLoaded = true;
		}
	}
#else
	void LoadOpenGLFunctions()
	{
		if (!g_glFunctionsLoaded)
		{
			gladLoadGL(nullptr);
			g_glFunctionsLoaded = true;
		}
	}
#endif

	[[nodiscard]] KeyCode MapKey(const int key)
	{
		if (key >= 'a' && key <= 'z')
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (key - 'a'));
		}
		if (key >= 'A' && key <= 'Z')
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (key - 'A'));
		}
		if (key >= '0' && key <= '9')
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::NUM_0) + (key - '0'));
		}

		switch (key)
		{
		case FL_Enter:
		case FL_KP_Enter: return KeyCode::RETURN;
		case FL_Escape: return KeyCode::ESCAPE;
		case FL_BackSpace: return KeyCode::BACKSPACE;
		case FL_Tab: return KeyCode::TAB;
		case ' ': return KeyCode::SPACE;
		case FL_Delete: return KeyCode::DEL;
		case FL_Left: return KeyCode::LEFT;
		case FL_Right: return KeyCode::RIGHT;
		case FL_Up: return KeyCode::UP;
		case FL_Down: return KeyCode::DOWN;
		case FL_Shift_L: return KeyCode::LEFT_SHIFT;
		case FL_Shift_R: return KeyCode::RIGHT_SHIFT;
		case FL_Control_L: return KeyCode::LEFT_CONTROL;
		case FL_Control_R: return KeyCode::RIGHT_CONTROL;
		case FL_Alt_L: return KeyCode::LEFT_ALT;
		case FL_Alt_R: return KeyCode::RIGHT_ALT;
		case ',': return KeyCode::COMMA;
		case '.': return KeyCode::PERIOD;
		case '-': return KeyCode::MINUS;
		case '+': return KeyCode::PLUS;
		case '/': return KeyCode::SLASH;
		case ';': return KeyCode::SEMICOLON;
		case '=': return KeyCode::EQUALS;
		case '[': return KeyCode::LEFTBRACKET;
		case ']': return KeyCode::RIGHTBRACKET;
		case '\\': return KeyCode::BACKSLASH;
		case '`': return KeyCode::BACKQUOTE;
		default: break;
		}

		if (key >= FL_F && key <= FL_F + 11)
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::F1) + (key - FL_F));
		}

		return KeyCode::EMPTY;
	}

	void FeedModifiers()
	{
		const int state = Fl::event_state();
		InputSystem::FeedKey(KeyCode::LEFT_SHIFT, (state & FL_SHIFT) != 0);
		InputSystem::FeedKey(KeyCode::LEFT_CONTROL, (state & FL_CTRL) != 0);
		InputSystem::FeedKey(KeyCode::LEFT_ALT, (state & FL_ALT) != 0);
	}

	int GlobalHandler(const int event)
	{
		if (event != FL_KEYDOWN && event != FL_KEYUP && event != FL_SHORTCUT)
		{
			return 0;
		}

		FeedModifiers();

		const KeyCode keyCode = MapKey(Fl::event_key());
		if (keyCode != KeyCode::EMPTY)
		{
			InputSystem::FeedKey(keyCode, event != FL_KEYUP);
		}

		// Let the focused widget (and menus) handle the event too.
		return 0;
	}
}

class EditorViewport : public Fl_Gl_Window
{
public:
	EditorViewport(int x, int y, int w, int h)
		: Fl_Gl_Window(x, y, w, h)
	{
		mode(FL_RGB8 | FL_DOUBLE | FL_DEPTH | FL_OPENGL3);
		box(FL_NO_BOX);
	}

	void resize(int x, int y, int w, int h) override
	{
		Fl_Gl_Window::resize(x, y, w, h);
		if (w > 0 && h > 0)
		{
			Window::SetResolution(w, h);
		}
	}

	void draw() override
	{
		LoadOpenGLFunctions();

		glViewport(0, 0, pixel_w(), pixel_h());
		glDisable(GL_SCISSOR_TEST);
		glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		const std::shared_ptr<Camera> camera = FindActiveCamera();
		if (!camera)
		{
			return;
		}

		const unsigned int frameBufferId = camera->GetFrameBufferId();
		const int width = camera->GetWidth();
		const int height = camera->GetHeight();
		if (frameBufferId == 0 || width <= 0 || height <= 0)
		{
			return;
		}

		glBindFramebuffer(GL_READ_FRAMEBUFFER, frameBufferId);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glDrawBuffer(GL_BACK);
		while (glGetError() != GL_NO_ERROR)
		{
		}
		glBlitFramebuffer(0, 0, width, height, 0, 0, pixel_w(), pixel_h(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		if (!m_reportedFirstFrame)
		{
			m_reportedFirstFrame = true;
			Debug::Print("[FLTK] Viewport first frame: camera " + std::to_string(width) + "x" + std::to_string(height)
				+ ", framebuffer " + std::to_string(frameBufferId) + ", blit " + std::to_string(pixel_w()) + "x" + std::to_string(pixel_h())
				+ ", gl error " + std::to_string(glGetError()), true);
		}
	}

	int handle(int event) override
	{
		switch (event)
		{
		case FL_PUSH:
			take_focus();
			InputSystem::mousePosition = Vector2(static_cast<float>(Fl::event_x() - x()), static_cast<float>(Fl::event_y() - y()));
			if (Fl::event_button() == FL_LEFT_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_LEFT, true);
			else if (Fl::event_button() == FL_RIGHT_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_RIGHT, true);
			else if (Fl::event_button() == FL_MIDDLE_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_MIDDLE, true);
			return 1;

		case FL_RELEASE:
			if (Fl::event_button() == FL_LEFT_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_LEFT, false);
			else if (Fl::event_button() == FL_RIGHT_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_RIGHT, false);
			else if (Fl::event_button() == FL_MIDDLE_MOUSE)
				InputSystem::FeedKey(KeyCode::MOUSE_MIDDLE, false);
			return 1;

		case FL_MOVE:
		case FL_DRAG:
			InputSystem::mousePosition = Vector2(static_cast<float>(Fl::event_x() - x()), static_cast<float>(Fl::event_y() - y()));
			return 1;

		case FL_MOUSEWHEEL:
			InputSystem::mouseWheel += static_cast<float>(Fl::event_dy());
			return 1;

		case FL_FOCUS:
		case FL_UNFOCUS:
			return 1;

		default:
			return Fl_Gl_Window::handle(event);
		}
	}

private:
	bool m_reportedFirstFrame = false;
};

namespace
{
	void LayoutShell(int width, int height)
	{
		if (width <= 0 || height <= 0)
		{
			return;
		}

		if (g_menuBar)
		{
			g_menuBar->resize(0, 0, width, kMenuHeight);
		}

		if (g_dock)
		{
			bones_fltheme_dock_layout(g_dock, 0, kMenuHeight, width, height - kMenuHeight);

			int centerX = 0;
			int centerY = kMenuHeight;
			int centerWidth = width;
			int centerHeight = height - kMenuHeight;
			bones_fltheme_dock_center(g_dock, &centerX, &centerY, &centerWidth, &centerHeight);
			// Keep the splitter boundary outside the GL subwindow so Fl_Tile
			// can receive the drag.
			centerX += kViewportInset;
			centerY += kViewportInset;
			centerWidth = std::max(1, centerWidth - 2 * kViewportInset);
			centerHeight = std::max(1, centerHeight - 2 * kViewportInset);
			if (g_viewport)
			{
				g_viewport->resize(centerX, centerY, centerWidth, centerHeight);
			}
		}

		g_lastWidth = width;
		g_lastHeight = height;
	}

	class EditorRootWindow : public Fl_Double_Window
	{
	public:
		EditorRootWindow(int w, int h, const char* title)
			: Fl_Double_Window(w, h, title)
		{
		}

		void resize(int x, int y, int w, int h) override
		{
			Fl_Double_Window::resize(x, y, w, h);
			LayoutShell(w, h);
		}

		void SetMenuBar(Fl_Menu_Bar* menuBar)
		{
			m_menuBar = menuBar;
			g_menuBar = menuBar;
		}

	private:
		Fl_Menu_Bar* m_menuBar = nullptr;
	};

	void QuitCallback(Fl_Widget*, void*)
	{
		Engine::Quit();
	}

	void ThemeCallback(Fl_Widget*, void* data)
	{
		EditorWindow::ApplyTheme(static_cast<const char*>(data));
	}

	std::string ChooseDirectory(const char* title)
	{
		Fl_Native_File_Chooser chooser;
		chooser.type(Fl_Native_File_Chooser::BROWSE_DIRECTORY);
		chooser.title(title);
		if (chooser.show() != 0 || !chooser.filename())
		{
			return std::string();
		}

		std::string path = chooser.filename();
		if (!path.empty() && path.back() != '/' && path.back() != '\\')
		{
			path += '/';
		}
		return path;
	}

	void NewProjectCallback(Fl_Widget*, void*)
	{
		const char* name = fl_input("Project name:", "MyProject");
		if (!name || name[0] == '\0')
		{
			return;
		}

		const std::string folder = ChooseDirectory("Choose the project folder");
		if (folder.empty())
		{
			return;
		}

		if (ProjectManager::CreateProject(name, folder))
		{
			Debug::Print("-------- Project created --------", true);
		}
		else
		{
			Debug::PrintError("-------- Failed to create the project --------", true);
		}
		Window::UpdateWindowTitle();
	}

	void OpenProjectCallback(Fl_Widget*, void*)
	{
		const std::string folder = ChooseDirectory("Open a Bones project");
		if (folder.empty())
		{
			return;
		}

		if (ProjectManager::LoadProject(folder) == ProjectLoadingErrors::Success)
		{
			Debug::Print("-------- Project loaded --------", true);
		}
		else
		{
			Debug::PrintError("-------- Failed to load the project --------", true);
		}
		Window::UpdateWindowTitle();
	}

	void SaveSceneCallback(Fl_Widget*, void*)
	{
		EditorWindow::SaveCurrentScene();
	}

	void ResetLayoutCallback(Fl_Widget*, void*)
	{
		bones_fltheme_dock_reset(g_dock);
	}

	void BuildLayout(EditorRootWindow* root)
	{
		const int width = root->w();
		const int height = root->h();

		Fl_Menu_Bar* menuBar = new Fl_Menu_Bar(0, 0, width, kMenuHeight);
		menuBar->add("&File/&New Project...", FL_CTRL + 'n', NewProjectCallback);
		menuBar->add("&File/&Open Project...", FL_CTRL + 'o', OpenProjectCallback);
		menuBar->add("&File/&Save Scene", FL_CTRL + 's', SaveSceneCallback);
		menuBar->add("&File/", 0, nullptr, nullptr, FL_MENU_DIVIDER);
		menuBar->add("&File/&Quit", FL_CTRL + 'q', QuitCallback);
		menuBar->add("&View/&Reset Layout", 0, ResetLayoutCallback);
		menuBar->add("&View/", 0, nullptr, nullptr, FL_MENU_DIVIDER);
		menuBar->add("&View/&Breeze Dark", 0, ThemeCallback, const_cast<char*>("breeze-dark"), FL_MENU_RADIO);
		menuBar->add("&View/&Breeze Light", 0, ThemeCallback, const_cast<char*>("breeze-light"), FL_MENU_RADIO);
		menuBar->add("&View/&Flat", 0, ThemeCallback, const_cast<char*>("flat"), FL_MENU_RADIO);
		root->SetMenuBar(menuBar);

		// Closing the window must stop the engine loop, not just hide the shell.
		root->callback([](Fl_Widget*, void*) { Engine::Quit(); });

		// The dock and its themed panels live in the libstdc++ bridge so
		// fltheme's std:: types never cross the runtime boundary.
		g_dock = bones_fltheme_dock_create(root, 0, kMenuHeight, width, height - kMenuHeight);

		int centerX = 0;
		int centerY = kMenuHeight;
		int centerWidth = width;
		int centerHeight = height - kMenuHeight;
		bones_fltheme_dock_center(g_dock, &centerX, &centerY, &centerWidth, &centerHeight);

		g_viewport = new EditorViewport(centerX, centerY, centerWidth, centerHeight);
		bones_fltheme_build_shell_panels(g_dock);

		LayoutShell(width, height);

		root->end();
	}
}

int EditorWindow::Init()
{
	bones_fltheme_install("breeze-dark");

	EditorRootWindow* root = new EditorRootWindow(1600, 900, "Bones Engine");
	g_root = root;
	BuildLayout(root);

	// Theme the stock FLTK widgets (menu bar) and the bridge panel.
	bones_fltheme_apply(root);

	root->show();
	if (g_viewport)
	{
		g_viewport->make_current();
		LoadOpenGLFunctions();
		Window::SetResolution(g_viewport->w(), g_viewport->h());
	}

	Fl::add_handler(GlobalHandler);

	Debug::Print("-------- FLTK editor window initiated --------", true);
	return 0;
}

void EditorWindow::Stop()
{
	Fl::remove_handler(GlobalHandler);

	if (g_root)
	{
		g_root->hide();
		delete g_root;
	}

	g_root = nullptr;
	g_viewport = nullptr;
	g_dock = nullptr;
}

void EditorWindow::PollEvents()
{
	Fl::check();
}

void EditorWindow::MakeCurrent()
{
	if (g_viewport)
	{
		g_viewport->make_current();
	}
}

void EditorWindow::Update()
{
	if (!g_root || !g_viewport)
	{
		return;
	}

	if (g_root->w() != g_lastWidth || g_root->h() != g_lastHeight)
	{
		LayoutShell(g_root->w(), g_root->h());
	}

	// Fl_Tile moves nested groups during a splitter drag without resizing their
	// children. Reapply the ratios while the mouse is down and once on release.
	static bool wasDraggingDock = false;
	const bool draggingDock = Fl::pushed() != nullptr;
	if (g_dock && (draggingDock || wasDraggingDock))
	{
		bones_fltheme_dock_layout(g_dock, 0, kMenuHeight, g_root->w(), g_root->h() - kMenuHeight);
		if (!draggingDock && g_root)
		{
			g_root->redraw();
		}
	}
	wasDraggingDock = draggingDock;

	// Fl_Tile lets the user drag the pane borders; keep the GL viewport on the
	// rectangle the dock reserves for it.
	if (g_dock)
	{
		int centerX = 0;
		int centerY = 0;
		int centerWidth = 0;
		int centerHeight = 0;
		bones_fltheme_dock_center(g_dock, &centerX, &centerY, &centerWidth, &centerHeight);
		centerX += kViewportInset;
		centerY += kViewportInset;
		centerWidth = std::max(1, centerWidth - 2 * kViewportInset);
		centerHeight = std::max(1, centerHeight - 2 * kViewportInset);
		if (centerWidth > 0 && centerHeight > 0
			&& (g_viewport->x() != centerX || g_viewport->y() != centerY
				|| g_viewport->w() != centerWidth || g_viewport->h() != centerHeight))
		{
			g_viewport->resize(centerX, centerY, centerWidth, centerHeight);
		}
	}

	const int width = g_viewport->pixel_w();
	const int height = g_viewport->pixel_h();
	if (width <= 0 || height <= 0)
	{
		return;
	}

	const std::shared_ptr<Camera> camera = FindActiveCamera();
	if (camera)
	{
		camera->ChangeFrameBufferSize(Vector2Int(width, height));
	}

	g_viewport->redraw();
}

void EditorWindow::Flush()
{
	Fl::flush();
}

void EditorWindow::SetTitle(const std::string& title)
{
	if (g_root)
	{
		g_root->label(title.c_str());
		g_root->redraw();
	}
}

void EditorWindow::SetFullScreen(bool enable)
{
	if (!g_root)
	{
		return;
	}

	if (enable)
	{
		g_root->fullscreen();
	}
	else
	{
		g_root->fullscreen_off();
	}
}

void EditorWindow::ApplyTheme(const std::string& name)
{
	if (!bones_fltheme_set(name.c_str()))
	{
		return;
	}

	if (g_root)
	{
		bones_fltheme_apply(g_root);
		g_root->redraw();
	}
}

void EditorWindow::SaveCurrentScene()
{
	if (!ProjectManager::IsProjectLoaded())
	{
		return;
	}

	SceneManager::SaveScene(SaveSceneType::SaveSceneToFile);
	Window::UpdateWindowTitle();
}

int EditorWindow::GetWidth()
{
	return g_viewport ? g_viewport->w() : 0;
}

int EditorWindow::GetHeight()
{
	return g_viewport ? g_viewport->h() : 0;
}

bool EditorWindow::IsOpen()
{
	return g_root != nullptr && g_root->shown();
}

#endif
