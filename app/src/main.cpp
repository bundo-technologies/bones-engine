// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include <bones/api.h>

// The program lives in main.zig (bones_main). This shim exists only because
// the C library startup that runs the C++ global constructors owns the entry
// point: Zig's own _start would skip them. It stays until the engine has no
// more C++ static initialization.

extern "C" int bones_main(int argc, char* argv[]);

int main(int argc, char* argv[])
{
	return bones_main(argc, argv);
}
