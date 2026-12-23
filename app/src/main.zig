// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

const std = @import("std");
const builtin = @import("builtin");

// Generated from engine/src/bones/api.h by the translate-c step in build.zig.
const c = @import("bones_api");

// The PS3 toolchain is not a target Zig knows about; it reports itself as
// "other" on a PowerPC CPU. Keep the final sleep that avoids the crash on exit.
const is_ps3 = builtin.os.tag == .other and switch (builtin.cpu.arch) {
    .powerpc, .powerpc64, .powerpc64le => true,
    else => false,
};

// Only referenced on PS3 (see is_ps3), where the C library provides it.
extern fn sleep(seconds: c_uint) c_uint;

// The C library startup (crt) runs the C++ global constructors before calling
// main. build.zig disables Zig's own entry point so that this C `main` is the
// one the CRT calls: a Zig-owned _start would skip the constructors.
extern fn printf(format: [*:0]const u8, ...) c_int;

//------------------------------- Link to the API documentation: https://github.com/afolouyou/bones-engine

export fn bones_main(argc: c_int, argv: [*c][*c]u8) c_int {
    if (argc > 1 and argv[1] != null) {
        const first = std.mem.span(@as([*:0]const u8, @ptrCast(argv[1])));
        if (std.mem.eql(u8, first, "--version") or std.mem.eql(u8, first, "-v")) {
            _ = printf("%s %s\n", c.bones_engine_name(), c.bones_version());
            return 0;
        }
    }

    // Init engine through the stable C ABI.
    if (c.bones_init(argc, argv) != 0) {
        c.bones_log(c.BONES_LOG_ERROR, "-------- Engine failed to init --------");
        return -1;
    }

    // Engine and game loop
    c.bones_run();
    c.bones_log(c.BONES_LOG_INFO, "-------- Game loop ended --------");
    c.bones_stop();

    // Weird fix for PS3 to avoid crash on exit
    if (is_ps3) _ = sleep(3);

    return 0;
}
