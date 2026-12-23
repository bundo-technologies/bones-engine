// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "file_default.h"

#include <string>
#include <sstream>

#include <engine/engine_settings.h>
#include <engine/debug/debug.h>

#if defined(BONES_ZIG_FS)
#include "../../../zig/fs.h"
#endif

FileDefault::FileDefault(const std::string& _path) : File(_path)
{
}


FileDefault::~FileDefault()
{
	Close();
}

void FileDefault::Close()
{
#if defined(BONES_ZIG_FS)
	if (m_file != BZ_INVALID_HANDLE)
	{
		bz_file_close(m_file);
		m_file = BZ_INVALID_HANDLE;
	}
#else
	if (m_file.is_open())
	{
		m_file.close();
	}
#endif
}

void FileDefault::Write(const std::string& data)
{
	if (m_currentFileMode == FileMode::ReadOnly)
	{
		Debug::PrintError("[File::Write] The file is in Read Only mode");
		return;
	}

#if defined(BONES_ZIG_FS)
	if (m_file != BZ_INVALID_HANDLE)
	{
		bz_file_seek(m_file, 0, BZ_SEEK_END);
		bz_file_write(m_file, data.data(), data.size());
	}
#else
	if (m_file.is_open())
	{
		m_file.seekg(0, std::ios_base::end);
		m_file << data;
		m_file.flush();
	}
#endif
}

void FileDefault::Write(const unsigned char* data, size_t size)
{
	if (m_currentFileMode == FileMode::ReadOnly)
	{
		Debug::PrintError("[File::Write] The file is in Read Only mode");
		return;
	}

#if defined(BONES_ZIG_FS)
	if (m_file != BZ_INVALID_HANDLE)
	{
		bz_file_seek(m_file, 0, BZ_SEEK_END);
		bz_file_write(m_file, data, size);
	}
#else
	if (m_file.is_open())
	{
		m_file.seekg(0, std::ios_base::end);
		m_file.write(reinterpret_cast<const char*>(data), size);
		m_file.flush();
	}
#endif
}

std::string FileDefault::ReadAll()
{
	if (m_currentFileMode == FileMode::WriteOnly || m_currentFileMode == FileMode::WriteCreateFile)
	{
		Debug::PrintError("[File::ReadAll] The file is in Write mode");
		return "";
	}

#if defined(BONES_ZIG_FS)
	if (m_file == BZ_INVALID_HANDLE)
	{
		return "";
	}

	const int64_t fileSize = bz_file_size_handle(m_file);
	if (fileSize <= 0)
	{
		return "";
	}

	std::string data;
	data.resize(static_cast<size_t>(fileSize));
	bz_file_seek(m_file, 0, BZ_SEEK_SET);
	const int64_t readSize = bz_file_read(m_file, data.data(), data.size());
	if (readSize < 0)
	{
		return "";
	}
	data.resize(static_cast<size_t>(readSize));

	// Same line handling as the legacy getline loop: each line is followed by '\n'.
	std::stringstream allText;
	std::istringstream stream(data);
	std::string tempText;
	while (getline(stream, tempText))
	{
		allText << tempText;
		allText << "\n";
	}
	return allText.str();
#else
	std::stringstream allText;
	// Clear the eof/fail flags of a previous read, otherwise seekg and the reads would do nothing
	m_file.clear();
	m_file.seekg(0, std::ios_base::beg);
	std::string tempText;
	while (getline(m_file, tempText))
	{
		allText << tempText;
		allText << "\n";
	}
	return allText.str();
#endif
}

unsigned char* FileDefault::ReadAllBinary(size_t& size)
{
	if (m_currentFileMode == FileMode::WriteOnly || m_currentFileMode == FileMode::WriteCreateFile)
	{
		Debug::PrintError("[File::ReadAllBinary] The file is in Write mode");
		return nullptr;
	}

#if defined(BONES_ZIG_FS)
	if (m_file == BZ_INVALID_HANDLE)
	{
		size = 0;
		return nullptr;
	}

	const int64_t fileSize = bz_file_size_handle(m_file);
	if (fileSize <= 0)
	{
		size = 0;
		return nullptr;
	}

	char* data = new char[static_cast<size_t>(fileSize)];
	if (!data)
	{
		size = 0;
		return nullptr;
	}

	bz_file_seek(m_file, 0, BZ_SEEK_SET);
	const int64_t readSize = bz_file_read(m_file, reinterpret_cast<unsigned char*>(data), static_cast<size_t>(fileSize));
	if (readSize < 0)
	{
		delete[] data;
		size = 0;
		return nullptr;
	}
	size = static_cast<size_t>(readSize);
	return reinterpret_cast<unsigned char*>(data);
#else
	m_file.clear();
	m_file.seekg(0, std::ios_base::end);
	const std::streampos pos = m_file.tellg();
	m_file.seekg(0, std::ios_base::beg);
	if(pos <= 0)
	{
		size = 0;
		return nullptr;
	}

	char* data = new char[pos];
	if (!data) 
	{
		size = 0;
		return nullptr;
	}

	m_file.read(data, pos);
	size = pos;
	return reinterpret_cast<unsigned char*>(data);
#endif
}

unsigned char* FileDefault::ReadBinary(size_t offset, size_t size)
{
	if (m_currentFileMode == FileMode::WriteOnly || m_currentFileMode == FileMode::WriteCreateFile)
	{
		Debug::PrintError("[File::ReadBinary] The file is in Write mode");
		return nullptr;
	}

#if defined(BONES_ZIG_FS)
	if (m_file == BZ_INVALID_HANDLE)
	{
		return nullptr;
	}

	bz_file_seek(m_file, static_cast<int64_t>(offset), BZ_SEEK_SET);
	char* data = new char[size];
	bz_file_read(m_file, reinterpret_cast<unsigned char*>(data), size);

	return reinterpret_cast<unsigned char*>(data);
#else
	m_file.clear();
	m_file.seekg(offset, std::ios_base::beg);
	char* data = new char[size];
	m_file.read(data, size);

	return (unsigned char*)data;
#endif
}

bool FileDefault::CheckIfExist()
{
#if defined(BONES_ZIG_FS)
	if (m_file != BZ_INVALID_HANDLE)
	{
		return true;
	}
	return bz_file_exists(m_path.data(), m_path.size()) != 0;
#else
	bool exists = false;
	if (m_file.is_open())
	{
		exists = true;
	}
	else
	{
		const std::ios_base::openmode params = std::fstream::in;

		m_file.open(m_path, params);

		if (m_file.is_open())
		{
			exists = true;
		}
		m_file.close();
	}
	return exists;
#endif
}

bool FileDefault::Open(FileMode fileMode)
{
	m_currentFileMode = fileMode;

#if defined(BONES_ZIG_FS)
	if (m_file != BZ_INVALID_HANDLE)
	{
		// Same as the legacy fstream: opening an already open stream fails.
		return false;
	}

	int mode = BZ_OPEN_READ;
	if (fileMode == FileMode::WriteOnly)
		mode = BZ_OPEN_WRITE_APPEND;
	else if (fileMode == FileMode::WriteCreateFile)
		mode = BZ_OPEN_WRITE_CREATE;

	m_file = bz_file_open(m_path.data(), m_path.size(), mode);
	if (m_file == BZ_INVALID_HANDLE)
	{
		Debug::PrintError("[File::Open] Fail while creating and opening and creating file: " + m_path, true);
		return false;
	}
	return true;
#else
	bool isOpen = false;
	std::ios_base::openmode params = std::fstream::binary;
	if (fileMode == FileMode::WriteOnly || fileMode == FileMode::WriteCreateFile)
		params |= std::fstream::app;
	else
		params |= std::fstream::in;

	m_file.open(m_path, params);
	if (!m_file.is_open())
	{
		if (fileMode == FileMode::WriteCreateFile)
		{
			// Try to create the file
			params |= std::fstream::trunc;
			m_file.open(m_path, params);
			if (!m_file.is_open())
			{
				Debug::PrintError("[File::Open] Fail while creating and opening and creating file: " + m_path, true);
			}
			else
			{
				isOpen = true;
			}
		}
	}
	else
	{
		isOpen = true;
	}
	return isOpen;
#endif
}
