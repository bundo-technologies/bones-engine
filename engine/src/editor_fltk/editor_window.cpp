// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if defined(BONES_FLTK)

#include "editor_window.h"
#include "theme_bridge.h"

#include <memory>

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
#include <FL/fl_draw.H>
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

class EditorViewport;

namespace
{
	constexpr int kMenuHeight = 30;
	constexpr int kPanelWidth = 320;

	Fl_Double_Window* g_root = nullptr;
	EditorViewport* g_viewport = nullptr;
	void* g_themePanel = nullptr;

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

		const std::shared_ptr<Camera> camera = FindEditorCamera();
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

			if (m_menuBar)
				m_menuBar->resize(0, 0, w, kMenuHeight);
			if (g_viewport)
				g_viewport->resize(0, kMenuHeight, w - kPanelWidth, h - kMenuHeight);
			if (g_themePanel)
				bones_fltheme_layout_panel(g_themePanel, w - kPanelWidth, kMenuHeight, kPanelWidth, h - kMenuHeight);
		}

		void SetMenuBar(Fl_Menu_Bar* menuBar)
		{
			m_menuBar = menuBar;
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

	void BuildLayout(EditorRootWindow* root)
	{
		const int width = root->w();
		const int height = root->h();

		Fl_Menu_Bar* menuBar = new Fl_Menu_Bar(0, 0, width, kMenuHeight);
		menuBar->add("&File/&Quit", FL_CTRL + 'q', QuitCallback);
		menuBar->add("&View/&Breeze Dark", 0, ThemeCallback, const_cast<char*>("breeze-dark"), FL_MENU_RADIO);
		menuBar->add("&View/&Breeze Light", 0, ThemeCallback, const_cast<char*>("breeze-light"), FL_MENU_RADIO);
		menuBar->add("&View/&Flat", 0, ThemeCallback, const_cast<char*>("flat"), FL_MENU_RADIO);
		menuBar->add("&View/&Quit", 0, QuitCallback);
		root->SetMenuBar(menuBar);

		g_viewport = new EditorViewport(0, kMenuHeight, width - kPanelWidth, height - kMenuHeight);

		// Closing the window must stop the engine loop, not just hide the shell.
		root->callback([](Fl_Widget*, void*) { Engine::Quit(); });

		// The panel is built by the libstdc++ bridge so fltheme's std:: types
		// never cross the runtime boundary.
		g_themePanel = bones_fltheme_build_panel(root, width - kPanelWidth, kMenuHeight, kPanelWidth, height - kMenuHeight);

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
	g_themePanel = nullptr;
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

	const int width = g_viewport->pixel_w();
	const int height = g_viewport->pixel_h();
	if (width <= 0 || height <= 0)
	{
		return;
	}

	const std::shared_ptr<Camera> camera = FindEditorCamera();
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
