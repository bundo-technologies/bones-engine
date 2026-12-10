// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine
//
// Compiled with the system g++ (libstdc++), because fltheme is built against
// libstdc++ while the engine uses Zig's bundled libc++. This translation unit
// is the only place where fltheme's std:: types are owned; see theme_bridge.h.

#include "theme_bridge.h"

#include <memory>

#include <FL/Fl_Box.H>
#include <FL/Fl_Group.H>

#include <fltheme/theme.h>
#include <fltheme/widgets/Fl_Theme_Dock.h>

namespace
{
	std::shared_ptr<fltheme::Theme> g_theme;
	Fl_Widget* g_appliedRoot = nullptr;

	bool InstallTheme(const char* name)
	{
		const char* themeName = (name && name[0] != '\0') ? name : "breeze-dark";
		std::shared_ptr<fltheme::Theme> theme = fltheme::builtin_theme(themeName);
		if (!theme)
		{
			theme = fltheme::builtin_theme("breeze-light");
		}
		if (!theme)
		{
			return false;
		}

		g_theme = theme;
		fltheme::set_theme(theme);
		theme->install();
		return true;
	}

	fltheme::Fl_Theme_Dock* ToDock(void* dock)
	{
		return static_cast<fltheme::Fl_Theme_Dock*>(dock);
	}
}

extern "C"
{
	int bones_fltheme_install(const char* name)
	{
		return InstallTheme(name) ? 1 : 0;
	}

	int bones_fltheme_set(const char* name)
	{
		if (!InstallTheme(name))
		{
			return 0;
		}

		if (g_theme && g_appliedRoot)
		{
			g_theme->apply_to(g_appliedRoot);
		}
		return 1;
	}

	void bones_fltheme_apply(void* widget)
	{
		g_appliedRoot = static_cast<Fl_Widget*>(widget);
		if (g_theme && g_appliedRoot)
		{
			g_theme->apply_to(g_appliedRoot);
		}
	}

	void* bones_fltheme_dock_create(void* parent, int x, int y, int width, int height)
	{
		fltheme::Fl_Theme_Dock* dock = new fltheme::Fl_Theme_Dock(x, y, width, height);
		if (parent)
		{
			static_cast<Fl_Group*>(parent)->add(dock);
		}
		return dock;
	}

	void bones_fltheme_dock_add_panel(void* dock, int area, void* content, const char* title)
	{
		if (!dock || !content)
		{
			return;
		}

		ToDock(dock)->add_panel(static_cast<fltheme::Fl_Theme_Dock::Area>(area),
			static_cast<Fl_Widget*>(content), title ? title : "");
	}

	void bones_fltheme_dock_center(void* dock, int* x, int* y, int* width, int* height)
	{
		if (!dock || !x || !y || !width || !height)
		{
			return;
		}

		ToDock(dock)->center_rect(*x, *y, *width, *height);
	}

	void bones_fltheme_dock_layout(void* dock, int x, int y, int width, int height)
	{
		if (!dock)
		{
			return;
		}

		ToDock(dock)->resize(x, y, width, height);
	}

	void bones_fltheme_dock_reset(void* dock)
	{
		if (!dock)
		{
			return;
		}

		ToDock(dock)->set_split_sizes(0.22f, 0.24f, 0.24f, 0.55f);
	}

	void bones_fltheme_build_shell_panels(void* dock)
	{
		if (!dock)
		{
			return;
		}

		Fl_Box* hierarchy = new Fl_Box(0, 0, 1, 1, "Hierarchy\n\nGameObjects and components\narrive in M2.");
		hierarchy->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
		bones_fltheme_dock_add_panel(dock, BONES_DOCK_LEFT_TOP, hierarchy, "Hierarchy");

		Fl_Box* explorer = new Fl_Box(0, 0, 1, 1, "File Explorer\n\nProject assets\narrive in M2.");
		explorer->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
		bones_fltheme_dock_add_panel(dock, BONES_DOCK_LEFT_BOTTOM, explorer, "Files");

		Fl_Box* inspector = new Fl_Box(0, 0, 1, 1, "Inspector\n\nReflection widgets\narrive in M2.");
		inspector->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
		bones_fltheme_dock_add_panel(dock, BONES_DOCK_RIGHT, inspector, "Inspector");

		Fl_Box* console = new Fl_Box(0, 0, 1, 1, "Console / Profiler\n\nLog and timings arrive in M4.");
		console->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
		bones_fltheme_dock_add_panel(dock, BONES_DOCK_BOTTOM, console, "Console");
	}
}
