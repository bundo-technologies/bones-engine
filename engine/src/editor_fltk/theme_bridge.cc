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
#include <fltheme/widgets/Fl_Theme_Button.h>
#include <fltheme/widgets/Fl_Theme_Input.h>

namespace
{
	std::shared_ptr<fltheme::Theme> g_theme;
	Fl_Widget* g_appliedRoot = nullptr;

	Fl_Box* g_title = nullptr;
	fltheme::Fl_Theme_Input* g_input = nullptr;
	fltheme::Fl_Theme_Button* g_button = nullptr;
	Fl_Box* g_hint = nullptr;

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

	void* bones_fltheme_build_panel(void* parent, int x, int y, int width, int height)
	{
		Fl_Group* group = new Fl_Group(x, y, width, height);
		group->box(FL_DOWN_BOX);

		g_title = new Fl_Box(x + 12, y + 12, width - 24, 24, "Inspector");
		g_title->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		g_input = new fltheme::Fl_Theme_Input(x + 12, y + 44, width - 24, 30);
		g_input->value("Smoke Cube");

		g_button = new fltheme::Fl_Theme_Button(x + 12, y + 86, width - 24, 30, "Apply");
		g_button->default_button(true);

		g_hint = new Fl_Box(x + 12, y + 132, width - 24, 70,
			"FLTK + fltheme spike.\nHierarchy, file explorer and\nthe real inspector arrive in M2.");
		g_hint->align(FL_ALIGN_TOP_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);

		group->end();

		if (parent)
		{
			static_cast<Fl_Group*>(parent)->add(group);
		}

		return group;
	}

	void bones_fltheme_layout_panel(void* panel, int x, int y, int width, int height)
	{
		Fl_Group* group = static_cast<Fl_Group*>(panel);
		if (!group)
		{
			return;
		}

		group->resize(x, y, width, height);
		if (g_title)
		{
			g_title->resize(x + 12, y + 12, width - 24, 24);
		}
		if (g_input)
		{
			g_input->resize(x + 12, y + 44, width - 24, 30);
		}
		if (g_button)
		{
			g_button->resize(x + 12, y + 86, width - 24, 30);
		}
		if (g_hint)
		{
			g_hint->resize(x + 12, y + 132, width - 24, 70);
		}
	}
}
