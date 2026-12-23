// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine
//
// C ABI of the Zig file system core (engine/zig/fs.zig).
//
// This header is plain C: no C++ types, no exceptions. Handles are opaque
// 32-bit values, BZ_INVALID_HANDLE means failure. A handle must be closed
// exactly once and must not be used concurrently from several threads (the
// same rule as a C FILE* or a std::fstream).
//
// Paths are byte strings (UTF-8 on POSIX, WTF-8 on Windows, like Zig's
// std.Io.Dir). They are NOT null terminated: every function takes an explicit
// length. Both '/' and '\\' are accepted by the operating system on Windows;
// bz_path_to_basic / bz_path_to_windows perform the engine's separator
// conversion.

#ifndef BONES_ZIG_FS_H
#define BONES_ZIG_FS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque handles. */
typedef uint32_t bz_file;
typedef uint32_t bz_dir;

#define BZ_INVALID_HANDLE 0xFFFFFFFFu

/* Open modes, matching the FileMode enum of engine/file_system/file.h. */
typedef enum bz_open_mode
{
	BZ_OPEN_READ = 0,        /* Read only, the file must exist. */
	BZ_OPEN_WRITE_APPEND = 1, /* Write, create if missing, position at end. */
	BZ_OPEN_WRITE_CREATE = 2  /* Write, create if missing, retry with truncate on failure. */
} bz_open_mode;

/* Seek origins, matching std::ios_base::seekdir. */
typedef enum bz_seek_origin
{
	BZ_SEEK_SET = 0,
	BZ_SEEK_CURRENT = 1,
	BZ_SEEK_END = 2
} bz_seek_origin;

/* Copy results, matching the CopyFileResult enum of file_system.h. */
#define BZ_COPY_SUCCESS 0
#define BZ_COPY_FAILED 1
#define BZ_COPY_ALREADY_EXISTS 2

/* ------------------------------------------------------------------ */
/* Files                                                              */
/* ------------------------------------------------------------------ */

/* Open a file. Returns BZ_INVALID_HANDLE on failure. */
bz_file bz_file_open(const char *path, size_t path_len, int mode);

/* Close a file handle. Closing an invalid handle is a no-op. */
void bz_file_close(bz_file file);

/* 1 if the handle is open. */
int bz_file_is_open(bz_file file);

/* 1 if the path exists (file or directory). */
int bz_file_exists(const char *path, size_t path_len);

/* Size of a file on disk, or -1 on failure. */
int64_t bz_file_size(const char *path, size_t path_len);

/* Size of an open file, or -1 on failure. */
int64_t bz_file_size_handle(bz_file file);

/* Current position, or -1 on failure. */
int64_t bz_file_tell(bz_file file);

/* Move the cursor. Returns 0 on success, -1 on failure. */
int bz_file_seek(bz_file file, int64_t offset, int origin);

/* Read at the cursor and advance it. Returns the byte count, or -1. */
int64_t bz_file_read(bz_file file, void *buffer, size_t size);

/* Write at the cursor and advance it. Returns the byte count, or -1. */
int64_t bz_file_write(bz_file file, const void *data, size_t size);

/* Read at an absolute offset without changing the cursor. Returns the byte
 * count, or -1. */
int64_t bz_file_read_at(bz_file file, uint64_t offset, void *buffer, size_t size);

/* Truncate or extend the file. Returns 0 on success, -1 on failure. */
int bz_file_truncate(bz_file file, uint64_t size);

/* ------------------------------------------------------------------ */
/* Paths and directories                                              */
/* ------------------------------------------------------------------ */

/* 1 if the path exists (file or directory). */
int bz_path_exists(const char *path, size_t path_len);

/* Create a directory and its parents. Returns 1 on success, 0 on failure. */
int bz_dir_create(const char *path, size_t path_len);

/* Remove a file or a directory tree. Returns 1 if removed, 0 if the path did
 * not exist, -1 on failure. */
int bz_path_delete(const char *path, size_t path_len);

/* Rename a file or directory. If replace is 0 the destination must not exist.
 * Returns 1 on success, 0 on failure. */
int bz_path_rename(const char *from, size_t from_len, const char *to, size_t to_len, int replace);

/* Copy a file. Returns one of BZ_COPY_*. */
int bz_path_copy(const char *from, size_t from_len, const char *to, size_t to_len, int replace);

/* The native path separator: '/' on POSIX, '\\' on Windows. */
char bz_path_separator(void);

/* Convert '\\' to '/' in place. Returns the length. */
size_t bz_path_to_basic(char *path, size_t path_len);

/* Convert '/' to '\\' in place. Returns the length. */
size_t bz_path_to_windows(char *path, size_t path_len);

/* Open a directory for iteration. Returns BZ_INVALID_HANDLE on failure. */
bz_dir bz_dir_open(const char *path, size_t path_len);

/* Get the next entry. Copies its name into name_buffer (at most its capacity).
 * Returns 1 on success, 0 at the end, -1 on error, -2 if the name does not fit.
 * name_len and is_directory are only written when 1 is returned. */
int bz_dir_next(bz_dir dir, char *name_buffer, size_t name_capacity, size_t *name_len, int *is_directory);

/* Close a directory handle. */
void bz_dir_close(bz_dir dir);

#ifdef __cplusplus
}
#endif

#endif /* BONES_ZIG_FS_H */
