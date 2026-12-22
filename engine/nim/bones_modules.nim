# SPDX-License-Identifier: MIT
#
# Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
#
# This file is part of Bones Engine

## Glue module for the Nim static library linked into the engine.
##
## The bones_* modules under modules/ are separate Nim projects, each with its
## own Nim runtime expectation. Linking two independently built static
## libraries would duplicate the Nim runtime, so the engine compiles them
## together through this single module: build.zig passes -d:bonesWithAudio
## and/or -d:bonesWithRhi (plus -d:bonesAudioDesktop on desktop) and links the
## one library this produces.
##
## The exported ba_* and rhi_core_* C ABI symbols come from the modules
## themselves; this file only forces them into the same compilation.

when defined(bonesWithAudio):
  import bones_audio

when defined(bonesWithRhi):
  import rhi_gl
