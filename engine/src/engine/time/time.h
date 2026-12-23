// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#pragma once

#include <engine/api.h>

#if defined(BONES_ZIG_TIME)
#include "../../../zig/time.h"
#endif

/**
* @brief Class to get time information (Delta time, elapsed time)
*/
class API Time
{
public:

	/**
	* @brief Get total scaled elapsed time
	* @brief Start at 0 when the game starts
	*/
	[[nodiscard]] static float GetTime()
	{
#if defined(BONES_ZIG_TIME)
		return bz_time_get_time();
#else
		return s_time;
#endif
	}

	/**
	* @brief Get total unscaled elapsed time (not affected by time scale)
	* @brief Start at 0 when the game starts
	*/
	[[nodiscard]] static float GetUnscaledTime()
	{
#if defined(BONES_ZIG_TIME)
		return bz_time_get_unscaled_time();
#else
		return s_unscaledTime;
#endif
	}

	/**
	* @brief Get scaled delta time, which is the time elapsed since the last frame * time scale
	*/
	[[nodiscard]] static float GetDeltaTime()
	{
#if defined(BONES_ZIG_TIME)
		return bz_time_get_delta_time();
#else
		return s_deltaTime;
#endif
	}
	/**
	* @brief Get unscaled delta time which is the time elapsed since the last frame (not affected by time scale)
	*/
	[[nodiscard]] static float GetUnscaledDeltaTime()
	{
#if defined(BONES_ZIG_TIME)
		return bz_time_get_unscaled_delta_time();
#else
		return s_unscaledDeltaTime;
#endif
	}

	/**
	* @brief Get time scale (Speed of the game)
	*/
	[[nodiscard]] static float GetTimeScale()
	{
#if defined(BONES_ZIG_TIME)
		return bz_time_get_time_scale();
#else
		return s_timeScale;
#endif
	}

	/**
	* @brief Set time scale
	* @param timeScale Time scale (minium 0)
	*/
	static void SetTimeScale(float timeScale);

private:
	friend class Engine;
	friend class GameplayManager;

	/**
	* @brief [Internal] Init time system
	*/
	static void Init();

	/**
	* [Internal] Set time values to 0
	*/
	static void Reset();

	/**
	* @brief [Internal] Update time values
	*/
	static void UpdateTime();

#if !defined(BONES_ZIG_TIME)
	static float s_timeScale;
	static float s_time;
	static float s_deltaTime;
	static float s_unscaledTime;
	static float s_unscaledDeltaTime;
#endif
};
