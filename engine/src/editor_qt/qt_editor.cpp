// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#if defined(BONES_QT)

#include "qt_editor.h"

#include "console_panel.h"
#include "file_explorer_panel.h"
#include "hierarchy_panel.h"
#include "inspector_panel.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <glad/gl.h>

#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDockWidget>
#include <QEvent>
#include <QFileDialog>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLWidget>
#include <QPalette>
#include <QPlainTextEdit>
#include <QStyleFactory>
#include <QSurfaceFormat>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <editor/command/command_manager.h>
#include <editor/editor.h>
#include <engine/engine.h>
#include <engine/debug/debug.h>
#include <engine/asset_management/project_manager.h>
#include <engine/scene_management/scene_manager.h>
#include <engine/ui/window.h>
#include <engine/graphics/camera.h>
#include <engine/graphics/graphics.h>
#include <engine/game_elements/gameobject.h>
#include <engine/graphics/3d_graphics/mesh_renderer.h>
#include <engine/inputs/input_system.h>
#if defined(BONES_VULKAN)
#include <engine/graphics/renderer/renderer_vulkan_scene.h>
#endif

namespace
{
	QApplication* g_app = nullptr;
	int g_qtArgc = 1;
	char g_qtArg0[] = "bones_editor";
	char* g_qtArgv[] = { g_qtArg0, nullptr };
	bool g_glLoaded = false;
	bool g_viewportPainted = false;

	class QtEditorViewport;
	class QtEditorWindow;
	class QtInputFilter;

	QtEditorWindow* g_window = nullptr;
	QtEditorViewport* g_viewport = nullptr;
	QtInputFilter* g_inputFilter = nullptr;

	// Experimental Vulkan viewport: render offscreen with Vulkan, read back to
	// a QImage and let the widget paint it. OpenGL stays the default path.
	bool g_vulkanViewport = false;
	QAction* g_vulkanViewportAction = nullptr;
	QImage g_vulkanFrame;
	bool g_vulkanViewportFrameReported = false;
	bool g_vulkanViewportFailureReported = false;
#if defined(BONES_VULKAN)
	std::unique_ptr<VulkanSceneRenderer> g_vulkanSceneRenderer;
	int g_vulkanSceneWidth = 0;
	int g_vulkanSceneHeight = 0;
#endif

	GLADapiproc QtGetProcAddress(const char* name)
	{
		QOpenGLContext* context = QOpenGLContext::currentContext();
		if (!context || !name)
		{
			return nullptr;
		}
		return reinterpret_cast<GLADapiproc>(context->getProcAddress(QByteArray(name)));
	}

	bool LoadOpenGL()
	{
		if (g_glLoaded)
		{
			return true;
		}

		if (!QOpenGLContext::currentContext())
		{
			return false;
		}

		const int version = gladLoadGL(QtGetProcAddress);
		g_glLoaded = version != 0;
		return g_glLoaded;
	}

	std::shared_ptr<Camera> FindEditorCamera()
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

	KeyCode MapQtKey(const int key)
	{
		if (key >= Qt::Key_A && key <= Qt::Key_Z)
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (key - Qt::Key_A));
		}
		if (key >= Qt::Key_0 && key <= Qt::Key_9)
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::NUM_0) + (key - Qt::Key_0));
		}
		if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
		{
			return static_cast<KeyCode>(static_cast<int>(KeyCode::F1) + (key - Qt::Key_F1));
		}

		switch (key)
		{
		case Qt::Key_Return:
		case Qt::Key_Enter: return KeyCode::RETURN;
		case Qt::Key_Escape: return KeyCode::ESCAPE;
		case Qt::Key_Backspace: return KeyCode::BACKSPACE;
		case Qt::Key_Tab: return KeyCode::TAB;
		case Qt::Key_Space: return KeyCode::SPACE;
		case Qt::Key_Delete: return KeyCode::DEL;
		case Qt::Key_Left: return KeyCode::LEFT;
		case Qt::Key_Right: return KeyCode::RIGHT;
		case Qt::Key_Up: return KeyCode::UP;
		case Qt::Key_Down: return KeyCode::DOWN;
		case Qt::Key_Shift: return KeyCode::LEFT_SHIFT;
		case Qt::Key_Control: return KeyCode::LEFT_CONTROL;
		case Qt::Key_Alt: return KeyCode::LEFT_ALT;
		case Qt::Key_Comma: return KeyCode::COMMA;
		case Qt::Key_Period: return KeyCode::PERIOD;
		case Qt::Key_Minus: return KeyCode::MINUS;
		case Qt::Key_Plus: return KeyCode::PLUS;
		case Qt::Key_Slash: return KeyCode::SLASH;
		case Qt::Key_Semicolon: return KeyCode::SEMICOLON;
		case Qt::Key_Equal: return KeyCode::EQUALS;
		case Qt::Key_BracketLeft: return KeyCode::LEFTBRACKET;
		case Qt::Key_BracketRight: return KeyCode::RIGHTBRACKET;
		case Qt::Key_Backslash: return KeyCode::BACKSLASH;
		case Qt::Key_QuoteLeft: return KeyCode::BACKQUOTE;
		default: break;
		}

		return KeyCode::EMPTY;
	}

	void FeedModifiers(const QKeyEvent* event)
	{
		const Qt::KeyboardModifiers modifiers = event->modifiers();
		InputSystem::FeedKey(KeyCode::LEFT_SHIFT, (modifiers & Qt::ShiftModifier) != 0);
		InputSystem::FeedKey(KeyCode::LEFT_CONTROL, (modifiers & Qt::ControlModifier) != 0);
		InputSystem::FeedKey(KeyCode::LEFT_ALT, (modifiers & Qt::AltModifier) != 0);
	}

	bool IsTextEditingWidget(QWidget* widget)
	{
		if (!widget)
		{
			return false;
		}
		if (qobject_cast<QLineEdit*>(widget) || qobject_cast<QAbstractSpinBox*>(widget)
			|| qobject_cast<QTextEdit*>(widget) || qobject_cast<QPlainTextEdit*>(widget))
		{
			return true;
		}
		if (QComboBox* comboBox = qobject_cast<QComboBox*>(widget))
		{
			return comboBox->isEditable();
		}
		return false;
	}

	class QtInputFilter : public QObject
	{
	public:
		QtInputFilter()
		{
			// When the focus moves to a text widget, release the keys the engine
			// still thinks are held (they were pressed in the viewport).
			QObject::connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now)
				{
					if (IsTextEditingWidget(now))
					{
						ReleaseFedKeys();
					}
				});
		}

		bool eventFilter(QObject* watched, QEvent* event) override
		{
			(void)watched;
			if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
			{
				return false;
			}

			const bool pressed = event->type() == QEvent::KeyPress;
			QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);

			// Text widgets handle their own keys (including undo/redo), and menus
			// or modal dialogs must not drive the scene shortcuts while open.
			const bool engineKeyboardBlocked = IsTextEditingWidget(QApplication::focusWidget())
				|| QApplication::activePopupWidget() != nullptr
				|| QApplication::activeModalWidget() != nullptr;

			if (engineKeyboardBlocked)
			{
				// Presses are not fed to the engine; releases are forwarded only
				// for keys pressed before the focus moved here, so the engine does
				// not keep a key stuck.
				if (pressed)
				{
					ReleaseFedKeys();
					return false;
				}

				if (keyEvent->key() == Qt::Key_Shift || keyEvent->key() == Qt::Key_Control || keyEvent->key() == Qt::Key_Alt)
				{
					FeedModifiers(keyEvent);
				}
				if (m_fedKeys.erase(keyEvent->key()) > 0)
				{
					const KeyCode keyCode = MapQtKey(keyEvent->key());
					if (keyCode != KeyCode::EMPTY)
					{
						InputSystem::FeedKey(keyCode, false);
					}
				}
				return false;
			}

			FeedModifiers(keyEvent);
			const KeyCode keyCode = MapQtKey(keyEvent->key());
			if (keyCode != KeyCode::EMPTY)
			{
				InputSystem::FeedKey(keyCode, pressed);
				if (pressed)
				{
					m_fedKeys.insert(keyEvent->key());
				}
				else
				{
					m_fedKeys.erase(keyEvent->key());
				}
			}
			return false;
		}

	private:
		void ReleaseFedKeys()
		{
			for (int key : m_fedKeys)
			{
				const KeyCode keyCode = MapQtKey(key);
				if (keyCode != KeyCode::EMPTY)
				{
					InputSystem::FeedKey(keyCode, false);
				}
			}
			m_fedKeys.clear();
		}

		std::set<int> m_fedKeys;
	};

	class QtEditorViewport : public QOpenGLWidget
	{
	public:
		explicit QtEditorViewport(QWidget* parent = nullptr)
			: QOpenGLWidget(parent)
		{
			setFocusPolicy(Qt::StrongFocus);
			setMinimumSize(320, 240);
			setMouseTracking(true);
		}

		void initializeGL() override
		{
			LoadOpenGL();
		}

		void resizeGL(int w, int h) override
		{
			(void)w;
			(void)h;
			Window::SetResolution(width(), height());
		}

		void paintGL() override
		{
			if (!LoadOpenGL())
			{
				return;
			}

			g_viewportPainted = true;

			const qreal ratio = devicePixelRatioF();
			const int pixelWidth = std::max(1, static_cast<int>(width() * ratio));
			const int pixelHeight = std::max(1, static_cast<int>(height() * ratio));

			if (g_vulkanViewport && !m_vulkanFrame.isNull() && DrawVulkanFrame(pixelWidth, pixelHeight))
			{
				return;
			}

			const GLuint target = static_cast<GLuint>(defaultFramebufferObject());
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
			glViewport(0, 0, pixelWidth, pixelHeight);
			glDisable(GL_SCISSOR_TEST);
			glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

			const std::shared_ptr<Camera> camera = FindEditorCamera();
			if (!camera)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, target);
				return;
			}

			// Blit the single-sample resolved target: the MSAA target can only be
			// resolved at matching size and cannot be scaled into the widget.
			const unsigned int frameBufferId = camera->GetResolveFrameBufferId();
			const int cameraWidth = camera->GetWidth();
			const int cameraHeight = camera->GetHeight();
			if (frameBufferId == 0 || cameraWidth <= 0 || cameraHeight <= 0)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, target);
				return;
			}

			glBindFramebuffer(GL_READ_FRAMEBUFFER, frameBufferId);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
			glReadBuffer(GL_COLOR_ATTACHMENT0);
			glBlitFramebuffer(0, 0, cameraWidth, cameraHeight, 0, 0, pixelWidth, pixelHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			glBindFramebuffer(GL_FRAMEBUFFER, target);
		}

		static GLuint CompileShader(GLenum type, const char* source)
		{
			const GLuint shader = glCreateShader(type);
			glShaderSource(shader, 1, &source, nullptr);
			glCompileShader(shader);
			GLint compiled = 0;
			glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
			if (compiled != GL_TRUE)
			{
				char log[512] = {};
				glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
				Debug::PrintError(std::string("[QtEditor] Vulkan viewport shader failed: ") + log, true);
				glDeleteShader(shader);
				return 0;
			}
			return shader;
		}

		bool InitializeVulkanFramePipeline()
		{
			static const char* vertexSource = R"(#version 330 core
out vec2 vUv;
void main()
{
	vec2 positions[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
	vec2 position = positions[gl_VertexID];
	// The readback is top-down, OpenGL textures are bottom-up.
	vUv = vec2(position.x * 0.5 + 0.5, 0.5 - position.y * 0.5);
	gl_Position = vec4(position, 0.0, 1.0);
})";
			static const char* fragmentSource = R"(#version 330 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D frameTexture;
void main()
{
	fragColor = texture(frameTexture, vUv);
})";

			const GLuint vertexShader = CompileShader(GL_VERTEX_SHADER, vertexSource);
			const GLuint fragmentShader = CompileShader(GL_FRAGMENT_SHADER, fragmentSource);
			if (vertexShader == 0 || fragmentShader == 0)
				return false;

			m_vulkanProgram = glCreateProgram();
			glAttachShader(m_vulkanProgram, vertexShader);
			glAttachShader(m_vulkanProgram, fragmentShader);
			glLinkProgram(m_vulkanProgram);
			glDeleteShader(vertexShader);
			glDeleteShader(fragmentShader);

			GLint linked = 0;
			glGetProgramiv(m_vulkanProgram, GL_LINK_STATUS, &linked);
			if (linked != GL_TRUE)
			{
				char log[512] = {};
				glGetProgramInfoLog(m_vulkanProgram, sizeof(log), nullptr, log);
				Debug::PrintError(std::string("[QtEditor] Vulkan viewport program failed: ") + log, true);
				glDeleteProgram(m_vulkanProgram);
				m_vulkanProgram = 0;
				return false;
			}

			m_vulkanTextureLocation = glGetUniformLocation(m_vulkanProgram, "frameTexture");
			glGenVertexArrays(1, &m_vulkanVao);
			glGenTextures(1, &m_vulkanTexture);
			glBindTexture(GL_TEXTURE_2D, m_vulkanTexture);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glBindTexture(GL_TEXTURE_2D, 0);
			return true;
		}

		bool DrawVulkanFrame(const int pixelWidth, const int pixelHeight)
		{
			if (m_vulkanProgram == 0 && !InitializeVulkanFramePipeline())
				return false;

			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(defaultFramebufferObject()));
			glViewport(0, 0, pixelWidth, pixelHeight);
			glDisable(GL_SCISSOR_TEST);
			glDisable(GL_DEPTH_TEST);
			glDisable(GL_BLEND);
			glDisable(GL_CULL_FACE);

			glUseProgram(m_vulkanProgram);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, m_vulkanTexture);
			if (m_vulkanFrameDirty)
			{
				const QImage& image = m_vulkanFrame;
				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(image.bytesPerLine() / 4));
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0,
					GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
				glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
				m_vulkanFrameDirty = false;
			}
			glUniform1i(m_vulkanTextureLocation, 0);
			glBindVertexArray(m_vulkanVao);
			glDrawArrays(GL_TRIANGLES, 0, 3);
			glBindVertexArray(0);
			glUseProgram(0);
			glBindTexture(GL_TEXTURE_2D, 0);
			return true;
		}

		void SetVulkanFrame(const QImage& frame)
		{
			m_vulkanFrame = frame;
			m_vulkanFrameDirty = true;
		}

		void mousePressEvent(QMouseEvent* event) override
		{
			setFocus();
			const QPointF position = event->position();
			InputSystem::mousePosition = Vector2(static_cast<float>(position.x()), static_cast<float>(position.y()));
			switch (event->button())
			{
			case Qt::LeftButton:
			{
				// Pick in the viewport (coordinates must be in device pixels).
				const qreal ratio = devicePixelRatioF();
				const std::weak_ptr<GameObject> picked = Graphics::PickGameObjectAt(static_cast<float>(position.x() * ratio), static_cast<float>(position.y() * ratio));
				Editor::SetSelectedGameObject(picked.lock());
				InputSystem::FeedKey(KeyCode::MOUSE_LEFT, true);
				break;
			}
			case Qt::RightButton: InputSystem::FeedKey(KeyCode::MOUSE_RIGHT, true); break;
			case Qt::MiddleButton: InputSystem::FeedKey(KeyCode::MOUSE_MIDDLE, true); break;
			default: break;
			}
			event->accept();
		}

		void mouseReleaseEvent(QMouseEvent* event) override
		{
			switch (event->button())
			{
			case Qt::LeftButton: InputSystem::FeedKey(KeyCode::MOUSE_LEFT, false); break;
			case Qt::RightButton: InputSystem::FeedKey(KeyCode::MOUSE_RIGHT, false); break;
			case Qt::MiddleButton: InputSystem::FeedKey(KeyCode::MOUSE_MIDDLE, false); break;
			default: break;
			}
			event->accept();
		}

		void mouseMoveEvent(QMouseEvent* event) override
		{
			const QPointF position = event->position();
			InputSystem::mousePosition = Vector2(static_cast<float>(position.x()), static_cast<float>(position.y()));
			event->accept();
		}

		void wheelEvent(QWheelEvent* event) override
		{
			InputSystem::mouseWheel += static_cast<float>(event->angleDelta().y()) / 120.0f;
			event->accept();
		}

	private:
		QImage m_vulkanFrame;
		bool m_vulkanFrameDirty = false;
		GLuint m_vulkanProgram = 0;
		GLuint m_vulkanVao = 0;
		GLuint m_vulkanTexture = 0;
		GLint m_vulkanTextureLocation = -1;
	};

	class QtEditorWindow : public QMainWindow
	{
	public:
		QtEditorWindow()
		{
			setWindowTitle("Bones Engine 0.01");
			resize(1600, 900);
			setMinimumSize(900, 600);
			setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks);

			m_viewport = new QtEditorViewport(this);
			setCentralWidget(m_viewport);

			m_hierarchy = MakeDock("Hierarchy", new HierarchyPanel(this));
			addDockWidget(Qt::LeftDockWidgetArea, m_hierarchy);
			m_files = MakeDock("Files", new FileExplorerPanel(this));
			splitDockWidget(m_hierarchy, m_files, Qt::Vertical);
			m_inspector = MakeDock("Inspector", new InspectorPanel(this));
			addDockWidget(Qt::RightDockWidgetArea, m_inspector);
			m_console = MakeDock("Console", new ConsolePanel(this));
			addDockWidget(Qt::BottomDockWidgetArea, m_console);

			BuildMenus();

			QTimer::singleShot(0, this, [this]()
			{
				resizeDocks({ m_hierarchy, m_files, m_inspector }, { 320, 320, 360 }, Qt::Horizontal);
				resizeDocks({ m_hierarchy, m_files, m_console }, { 380, 400, 220 }, Qt::Vertical);
				m_defaultState = saveState();
			});
		}

		QtEditorViewport* viewport() const
		{
			return m_viewport;
		}

		void SaveCurrentScene()
		{
			QtEditor::SaveCurrentScene();
		}

	protected:
		void closeEvent(QCloseEvent* event) override
		{
			Engine::Quit();
			event->accept();
		}

	private:
		QDockWidget* MakeDock(const QString& title, QWidget* content)
		{
			QDockWidget* dock = new QDockWidget(title, this);
			dock->setObjectName(title);
			dock->setAllowedAreas(Qt::AllDockWidgetAreas);
			dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
			dock->setWidget(content);
			return dock;
		}

		QAction* AddAction(QMenu* menu, const QString& text, const QKeySequence& shortcut, std::function<void()> callback)
		{
			QAction* action = menu->addAction(text);
			if (!shortcut.isEmpty())
			{
				action->setShortcut(shortcut);
				// Window shortcuts need an active window, which Xvfb (no window
				// manager) does not always provide. Editor actions are global.
				action->setShortcutContext(Qt::ApplicationShortcut);
			}
			connect(action, &QAction::triggered, this, [callback]() { callback(); });
			return action;
		}

		void BuildMenus()
		{
			QMenu* fileMenu = menuBar()->addMenu("&File");
			AddAction(fileMenu, "&New Project...", QKeySequence::New, [this]() { NewProject(); });
			AddAction(fileMenu, "&Open Project...", QKeySequence::Open, [this]() { OpenProject(); });
			AddAction(fileMenu, "&Save Scene", QKeySequence::Save, [this]() { SaveCurrentScene(); });
			fileMenu->addSeparator();
			AddAction(fileMenu, "&Quit", QKeySequence::Quit, []() { Engine::Quit(); });

			// Native actions: the engine shortcut path reads InputSystem, which
			// is blocked while no ImGui game menu has focus (always the case in
			// the Qt editor).
			QMenu* editMenu = menuBar()->addMenu("&Edit");
			AddAction(editMenu, "&Undo", QKeySequence::Undo, []() { CommandManager::Undo(); });
			AddAction(editMenu, "&Redo", QKeySequence::Redo, []() { CommandManager::Redo(); });
			editMenu->addSeparator();
			AddAction(editMenu, "&Delete", QKeySequence::Delete, []() { Editor::DeleteSelectedGameObjects(); });

			QMenu* viewMenu = menuBar()->addMenu("&View");
			AddAction(viewMenu, "&Reset Layout", QKeySequence(), [this]() { ResetLayout(); });
			viewMenu->addSeparator();
			QAction* toggleHierarchy = m_hierarchy->toggleViewAction();
			toggleHierarchy->setText("&Hierarchy");
			viewMenu->addAction(toggleHierarchy);
			QAction* toggleFiles = m_files->toggleViewAction();
			toggleFiles->setText("&Files");
			viewMenu->addAction(toggleFiles);
			QAction* toggleInspector = m_inspector->toggleViewAction();
			toggleInspector->setText("&Inspector");
			viewMenu->addAction(toggleInspector);
			QAction* toggleConsole = m_console->toggleViewAction();
			toggleConsole->setText("&Console");
			viewMenu->addAction(toggleConsole);
			viewMenu->addSeparator();
			g_vulkanViewportAction = viewMenu->addAction("&Vulkan Viewport (experimental)");
			g_vulkanViewportAction->setCheckable(true);
			g_vulkanViewportAction->setChecked(g_vulkanViewport);
			connect(g_vulkanViewportAction, &QAction::toggled, this, [](bool checked) { g_vulkanViewport = checked; });
		}

		std::string ChooseDirectory(const QString& title) const
		{
			const QString directory = QFileDialog::getExistingDirectory(const_cast<QtEditorWindow*>(this), title);
			if (directory.isEmpty())
			{
				return std::string();
			}

			std::string path = directory.toStdString();
			if (!path.empty() && path.back() != '/' && path.back() != '\\')
			{
				path += '/';
			}
			return path;
		}

		void NewProject()
		{
			bool accepted = false;
			const QString name = QInputDialog::getText(this, "New Project", "Project name:", QLineEdit::Normal, "MyProject", &accepted);
			if (!accepted || name.isEmpty())
			{
				return;
			}

			const std::string folder = ChooseDirectory("Choose the project folder");
			if (folder.empty())
			{
				return;
			}

			if (ProjectManager::CreateProject(name.toStdString(), folder))
			{
				Debug::Print("-------- Project created --------", true);
			}
			else
			{
				Debug::PrintError("-------- Failed to create the project --------", true);
			}
			Window::UpdateWindowTitle();
		}

		void OpenProject()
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

		void ResetLayout()
		{
			if (!m_defaultState.isEmpty())
			{
				restoreState(m_defaultState);
			}
			else
			{
				resizeDocks({ m_hierarchy, m_files, m_inspector }, { 320, 320, 360 }, Qt::Horizontal);
				resizeDocks({ m_hierarchy, m_files, m_console }, { 380, 400, 220 }, Qt::Vertical);
			}
		}

		QtEditorViewport* m_viewport = nullptr;
		QDockWidget* m_hierarchy = nullptr;
		QDockWidget* m_files = nullptr;
		QDockWidget* m_inspector = nullptr;
		QDockWidget* m_console = nullptr;
		QByteArray m_defaultState;
	};

	/**
	 * @brief Render the current editor scene offscreen with Vulkan and keep the
	 * readback as a QImage for the viewport paint.
	 *
	 * Route (a): one full readback per active viewport frame. This is the
	 * documented cost of showing a Vulkan frame inside a QOpenGLWidget.
	 */
	bool RenderVulkanViewportFrame()
	{
#if defined(BONES_VULKAN)
		if (!g_viewport)
			return false;

		const std::shared_ptr<Camera> camera = FindEditorCamera();
		if (!camera)
			return false;

		const qreal ratio = g_viewport->devicePixelRatioF();
		const int width = std::max(1, static_cast<int>(g_viewport->width() * ratio));
		const int height = std::max(1, static_cast<int>(g_viewport->height() * ratio));

		if (!g_vulkanSceneRenderer || width != g_vulkanSceneWidth || height != g_vulkanSceneHeight)
		{
			g_vulkanSceneRenderer = std::make_unique<VulkanSceneRenderer>();
			std::string errorOut;
			if (!g_vulkanSceneRenderer->Initialize(width, height, errorOut))
			{
				Debug::PrintError("[QtEditor] Vulkan viewport initialization failed: " + errorOut, true);
				g_vulkanSceneRenderer.reset();
				g_vulkanSceneWidth = 0;
				g_vulkanSceneHeight = 0;
				return false;
			}
			g_vulkanSceneWidth = width;
			g_vulkanSceneHeight = height;
		}

		std::vector<MeshRenderer*> meshRenderers;
		for (IDrawable* drawable : Graphics::s_orderedIDrawable)
		{
			MeshRenderer* meshRenderer = dynamic_cast<MeshRenderer*>(drawable);
			if (!meshRenderer || !meshRenderer->IsEnabled())
				continue;
			if (meshRenderer->GetGameObjectRaw() && !meshRenderer->GetGameObjectRaw()->IsLocalActive())
				continue;
			meshRenderers.push_back(meshRenderer);
		}
		if (meshRenderers.empty())
			return false;

		std::string errorOut;
		if (!g_vulkanSceneRenderer->DrawScene(meshRenderers, *camera, errorOut))
		{
			Debug::PrintError("[QtEditor] Vulkan viewport draw failed: " + errorOut, true);
			return false;
		}

		std::vector<unsigned char> pixels;
		if (!g_vulkanSceneRenderer->Readback(pixels, errorOut))
		{
			Debug::PrintError("[QtEditor] Vulkan viewport readback failed: " + errorOut, true);
			return false;
		}

		const QImage image(pixels.data(), width, height, width * 4, QImage::Format_RGBA8888);
		g_vulkanFrame = image.copy();
		return true;
#else
		return false;
#endif
	}

	void ApplyDarkPalette()
	{
		QApplication::setStyle(QStyleFactory::create("Fusion"));

		QPalette palette;
		palette.setColor(QPalette::Window, QColor(40, 42, 45));
		palette.setColor(QPalette::WindowText, QColor(220, 220, 220));
		palette.setColor(QPalette::Base, QColor(30, 31, 33));
		palette.setColor(QPalette::AlternateBase, QColor(46, 48, 51));
		palette.setColor(QPalette::ToolTipBase, QColor(50, 50, 50));
		palette.setColor(QPalette::ToolTipText, QColor(230, 230, 230));
		palette.setColor(QPalette::Text, QColor(220, 220, 220));
		palette.setColor(QPalette::Button, QColor(49, 51, 55));
		palette.setColor(QPalette::ButtonText, QColor(220, 220, 220));
		palette.setColor(QPalette::BrightText, Qt::red);
		palette.setColor(QPalette::Highlight, QColor(61, 174, 233));
		palette.setColor(QPalette::HighlightedText, QColor(20, 20, 20));
		palette.setColor(QPalette::Disabled, QPalette::Text, QColor(120, 120, 120));
		palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(120, 120, 120));
		qApp->setPalette(palette);
	}
}

int QtEditor::Init()
{
	QSurfaceFormat format;
	format.setRenderableType(QSurfaceFormat::OpenGL);
	format.setProfile(QSurfaceFormat::CoreProfile);
	format.setVersion(3, 3);
	format.setDepthBufferSize(24);
	format.setStencilBufferSize(8);
	// The widget target stays single-sampled: cameras already resolve their own
	// MSAA render targets, and blitting MSAA to the widget FBO must not mix
	// sample counts (8x camera vs 4x widget would be invalid).
	format.setSamples(0);
	QSurfaceFormat::setDefaultFormat(format);

	// Shared GL resources: the viewport context and any future texture preview
	// widget must see the same textures.
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	g_app = new QApplication(g_qtArgc, g_qtArgv);
	ApplyDarkPalette();

	g_window = new QtEditorWindow();
	g_viewport = g_window->viewport();
	g_vulkanViewport = Engine::GetArguments().vulkanViewport;
	if (g_vulkanViewportAction)
	{
		g_vulkanViewportAction->setChecked(g_vulkanViewport);
	}
	Debug::Print(std::string("-------- Vulkan viewport: ") + (g_vulkanViewport ? "enabled" : "disabled") + " --------", true);
	g_window->show();
	QApplication::processEvents();

	g_viewport->makeCurrent();
	if (!LoadOpenGL())
	{
		Debug::PrintError("[QtEditor] Failed to initialize OpenGL functions", true);
		return -1;
	}

	g_inputFilter = new QtInputFilter();
	g_app->installEventFilter(g_inputFilter);

	Window::SetResolution(g_viewport->width(), g_viewport->height());
	Debug::Print("-------- Qt editor window initiated --------", true);
	return 0;
}

void QtEditor::Stop()
{
	if (g_app && g_inputFilter)
	{
		g_app->removeEventFilter(g_inputFilter);
	}
	delete g_inputFilter;
	g_inputFilter = nullptr;

	if (g_window)
	{
		g_window->hide();
		delete g_window;
	}
	g_window = nullptr;
	g_viewport = nullptr;

#if defined(BONES_VULKAN)
	g_vulkanSceneRenderer.reset();
	g_vulkanSceneWidth = 0;
	g_vulkanSceneHeight = 0;
#endif
	g_vulkanFrame = QImage();

	delete g_app;
	g_app = nullptr;
	g_glLoaded = false;
	g_viewportPainted = false;
}

void QtEditor::PollEvents()
{
	if (g_app)
	{
		QApplication::processEvents(QEventLoop::AllEvents, 0);
	}
}

void QtEditor::MakeCurrent()
{
	if (g_viewport)
	{
		g_viewport->makeCurrent();
	}
}

void QtEditor::Update()
{
	if (!g_viewport)
	{
		return;
	}

	// processEvents() above may have painted the QOpenGLWidget and released
	// its context; the engine is about to issue GL calls.
	g_viewport->makeCurrent();

	// Qt paints in the same context and can leave its own VAO/program/texture
	// bound; drop the legacy renderer's caches once after a viewport paint.
	if (g_viewportPainted)
	{
		g_viewportPainted = false;
		Engine::GetRenderer().ResetStateCache();
	}

	const qreal ratio = g_viewport->devicePixelRatioF();
	const int width = std::max(1, static_cast<int>(g_viewport->width() * ratio));
	const int height = std::max(1, static_cast<int>(g_viewport->height() * ratio));

	const std::shared_ptr<Camera> camera = FindEditorCamera();
	if (camera)
	{
		camera->ChangeFrameBufferSize(Vector2Int(width, height));
	}

	if (g_vulkanViewport)
	{
		if (RenderVulkanViewportFrame())
		{
			g_viewport->SetVulkanFrame(g_vulkanFrame);
			if (!g_vulkanViewportFrameReported)
			{
				g_vulkanViewportFrameReported = true;
				Debug::Print("-------- Vulkan viewport frame rendered --------", true);
			}
		}
		else
		{
			g_viewport->SetVulkanFrame(QImage());
			if (!g_vulkanViewportFailureReported)
			{
				g_vulkanViewportFailureReported = true;
				Debug::PrintError("-------- Vulkan viewport frame unavailable, keeping OpenGL --------", true);
			}
		}
	}
	else
	{
		g_viewport->SetVulkanFrame(QImage());
	}

	g_viewport->update();
}

void QtEditor::Present()
{
	if (g_viewport)
	{
		g_viewport->update();
	}
	if (g_app)
	{
		QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 0);
	}
}

void QtEditor::SetTitle(const std::string& title)
{
	if (g_window)
	{
		g_window->setWindowTitle(QString::fromStdString(title));
	}
}

void QtEditor::SetFullScreen(bool enable)
{
	if (!g_window)
	{
		return;
	}

	if (enable)
	{
		g_window->showFullScreen();
	}
	else
	{
		g_window->showNormal();
	}
}

void QtEditor::SaveCurrentScene()
{
	if (!ProjectManager::IsProjectLoaded())
	{
		return;
	}

	SceneManager::SaveScene(SaveSceneType::SaveSceneToFile);
	Window::UpdateWindowTitle();
}

int QtEditor::GetWidth()
{
	return g_viewport ? g_viewport->width() : 0;
}

int QtEditor::GetHeight()
{
	return g_viewport ? g_viewport->height() : 0;
}

bool QtEditor::IsOpen()
{
	return g_window != nullptr && g_window->isVisible();
}

#endif
