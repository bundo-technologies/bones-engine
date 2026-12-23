// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "date_time.h"

#include <ctime>

#if defined(BONES_ZIG_TIME)

DateTime DateTime::GetNow()
{
    DateTime dateTime;
    std::time_t t = std::time(0);   // get time now
    std::tm* now = localtime(&t);

	if (now)
	{
		const BzDateTime zigDateTime = bz_date_time_from_tm(now->tm_sec, now->tm_min, now->tm_hour, now->tm_mday, now->tm_mon, now->tm_year);
		dateTime.second = zigDateTime.second;
		dateTime.minute = zigDateTime.minute;
		dateTime.hour = zigDateTime.hour;
		dateTime.day = zigDateTime.day;
		dateTime.month = zigDateTime.month;
		dateTime.year = zigDateTime.year;
	}
    return dateTime;
}

std::string DateTime::ToString() const
{
	const BzDateTime zigDateTime = { second, minute, hour, day, month, year };
	char buffer[64];
	const size_t length = bz_date_time_to_string(&zigDateTime, buffer, sizeof(buffer));
	return std::string(buffer, length);
}

#else

DateTime DateTime::GetNow()
{
    DateTime dateTime;
    std::time_t t = std::time(0);   // get time now
    std::tm* now = localtime(&t);

	if (now)
	{
		dateTime.second = now->tm_sec;
		dateTime.minute = now->tm_min;
		dateTime.hour = now->tm_hour;
		dateTime.day = now->tm_mday;
		dateTime.month = now->tm_mon + 1;
		dateTime.year = now->tm_year + 1900;
	}
    return dateTime;
}

std::string DateTime::ToString() const
{
	return std::to_string(hour) + ":" + std::to_string(minute) + ":" + std::to_string(second) + " " + std::to_string(day) + "/" + std::to_string(month) + "/" + std::to_string(year);
}

#endif
