const std = @import("std");

const EnginePaths = struct {
    // Source directories are walked at configure time, so a new file needs
    // this script (or its cache) to change before it is compiled. Any edit to
    // this file re-runs the configure step and picks up new sources.
    const engine_src = "engine/src";
    const third_party = "third_party";
    const app_src = "app/src";
    const app_assets = "app/assets";
    const app_res = "app/res";
};

fn collectSources(
    b: *std.Build,
    allocator: std.mem.Allocator,
    cpp_out: *std.ArrayList([]const u8),
    c_out: *std.ArrayList([]const u8),
    dir: []const u8,
) !void {
    const io = b.graph.io;
    var d = try std.Io.Dir.cwd().openDir(io, dir, .{ .iterate = true });
    defer d.close(io);
    var walker = try d.walk(allocator);
    defer walker.deinit();
    while (try walker.next(io)) |entry| {
        if (entry.kind != .file) continue;
        const ext = std.fs.path.extension(entry.path);
        const is_cpp = std.mem.eql(u8, ext, ".cpp");
        if (!is_cpp and !std.mem.eql(u8, ext, ".c")) continue;
        const full = try std.fs.path.join(allocator, &.{ dir, entry.path });
        defer allocator.free(full);
        const list = if (is_cpp) cpp_out else c_out;
        try list.append(allocator, b.dupe(full));
    }
}

fn pathIsDirectory(b: *std.Build, path: []const u8) bool {
    var dir = std.Io.Dir.cwd().openDir(b.graph.io, path, .{}) catch return false;
    dir.close(b.graph.io);
    return true;
}

/// Add the include flags of the system libstdc++ that Qt6 and the other system
/// C++ libraries were built against. Zig's bundled libc++ headers are disabled
/// with -nostdinc++; the real C++ include search path is read from g++ so that
/// both the Arch layout (/usr/include/c++/<version>/<triple>) and the Debian
/// one (/usr/include/<triple>/c++/<version>) work.
fn addSystemLibstdcppFlags(b: *std.Build, cpp_flags: *std.ArrayList([]const u8)) void {
    const allocator = b.allocator;
    cpp_flags.append(allocator, "-nostdinc++") catch @panic("OOM");

    // Build.run() only returns stdout and g++ prints the search path on
    // stderr, so merge both streams through the shell. This path only runs for
    // non-Windows targets, where /bin/sh is available.
    const output = b.run(&.{ "/bin/sh", "-c", "g++ -E -x c++ -v /dev/null 2>&1" });
    var found: usize = 0;
    var inSearchPath = false;
    var lines = std.mem.splitScalar(u8, output, '\n');
    while (lines.next()) |line| {
        if (!inSearchPath) {
            if (std.mem.indexOf(u8, line, "#include <...> search starts here") != null) inSearchPath = true;
            continue;
        }
        if (std.mem.indexOf(u8, line, "End of search list") != null) break;
        const dir = std.mem.trim(u8, line, " \r\t");
        // Keep the C++ library directories; the C and compiler ones are
        // already provided by Zig.
        if (dir.len == 0 or dir[0] != '/' or std.mem.indexOf(u8, dir, "c++") == null) continue;
        cpp_flags.append(allocator, "-I") catch @panic("OOM");
        cpp_flags.append(allocator, b.dupe(dir)) catch @panic("OOM");
        found += 1;
    }

    if (found == 0) {
        // Fallback for a g++ whose verbose output could not be parsed.
        const gcc_version = std.mem.trim(u8, b.run(&.{ "g++", "-dumpversion" }), " \r\n\t");
        const gcc_triple = std.mem.trim(u8, b.run(&.{ "g++", "-dumpmachine" }), " \r\n\t");
        const gcc_major = gcc_version[0..(std.mem.indexOfScalar(u8, gcc_version, '.') orelse gcc_version.len)];
        const candidates = [_][]const u8{
            b.fmt("/usr/include/c++/{s}", .{gcc_version}),
            b.fmt("/usr/include/c++/{s}/{s}", .{ gcc_version, gcc_triple }),
            b.fmt("/usr/include/{s}/c++/{s}", .{ gcc_triple, gcc_version }),
            b.fmt("/usr/include/c++/{s}", .{gcc_major}),
            b.fmt("/usr/include/c++/{s}/{s}", .{ gcc_major, gcc_triple }),
            b.fmt("/usr/include/{s}/c++/{s}", .{ gcc_triple, gcc_major }),
        };
        for (candidates, 0..) |dir, i| {
            var duplicate = false;
            for (candidates[0..i]) |previous| {
                if (std.mem.eql(u8, previous, dir)) duplicate = true;
            }
            if (duplicate or !pathIsDirectory(b, dir)) continue;
            cpp_flags.append(allocator, "-I") catch @panic("OOM");
            cpp_flags.append(allocator, dir) catch @panic("OOM");
            found += 1;
        }
    }

    if (found == 0) {
        @panic("Could not find the system libstdc++ C++ headers. Install g++ and the libstdc++ development headers (gcc on Arch, libstdc++-dev on Debian).");
    }
}

fn createEngineModule(
    b: *std.Build,
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.OptimizeMode,
    is_windows: bool,
    editor: bool,
    qt: bool,
    vulkan: bool,
    nim_audio: bool,
    nim_rhi: bool,
    game_include: ?[]const u8,
    cpp_sources: []const []const u8,
    c_sources: []const []const u8,
) *std.Build.Module {
    const use_system_libstdcpp = !is_windows;

    const mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        // On Linux, match the system libstdc++ used by Qt6 and the other
        // system C++ libraries. Zig's bundled libc++ is not ABI-compatible
        // with them. Windows still cross-compiles with Zig's bundled libc++.
        .link_libcpp = !use_system_libstdcpp,
        .link_libc = true,
    });

    mod.addIncludePath(b.path(EnginePaths.engine_src));
    mod.addIncludePath(b.path(EnginePaths.third_party));
    mod.addIncludePath(b.path(EnginePaths.third_party ++ "/bullet"));
    if (game_include) |include| mod.addIncludePath(b.path(include));
    mod.addCMacro("NOMINMAX", "1");
    mod.addCMacro("_CRT_SECURE_NO_WARNINGS", "1");
    if (editor) mod.addCMacro("EDITOR", "1");
    if (editor and qt) {
        mod.addCMacro("BONES_QT", "1");
    }
    if (vulkan) mod.addCMacro("BONES_VULKAN", "1");
    if (nim_audio or nim_rhi) {
        // The bones_* modules ship their C ABI headers under bindings/;
        // including the module root lets engine code use
        // <bones_audio/bindings/audio.h> and <bones_rhi/bindings/rhi_core.h>.
        mod.addIncludePath(b.path("modules"));
    }
    if (nim_audio) mod.addCMacro("BONES_AUDIO_NIM", "1");
    if (nim_rhi) mod.addCMacro("BONES_RHI_NIM", "1");
    if (optimize == .debug) mod.addCMacro("DEBUG", "1");
    if (is_windows) {
        mod.addCMacro("_WIN32", "1");
        mod.addCMacro("_WIN64", "1");
    } else {
        mod.addCMacro("__LINUX__", "1");
    }

    var cpp_flags: std.ArrayList([]const u8) = .empty;
    const base_cpp_flags = [_][]const u8{ "-std=c++17", "-fpermissive", "-Wno-everything" };
    for (base_cpp_flags) |flag| {
        cpp_flags.append(b.allocator, flag) catch @panic("OOM");
    }
    if (use_system_libstdcpp) {
        addSystemLibstdcppFlags(b, &cpp_flags);
    }
    if (editor and qt) {
        // Qt6's pkg-config metadata carries the include directories, required
        // macros (QT_WIDGETS_LIB, ...) and the linux-g++ mkspec path.
        const qt_cflags = b.run(&.{ "pkg-config", "--cflags", "Qt6Widgets", "Qt6OpenGLWidgets", "Qt6OpenGL" });
        var qt_it = std.mem.tokenizeAny(u8, qt_cflags, " \t\r\n");
        while (qt_it.next()) |flag| {
            cpp_flags.append(b.allocator, flag) catch @panic("OOM");
        }
    }

    mod.addCSourceFiles(.{
        .files = cpp_sources,
        .flags = cpp_flags.items,
    });
    mod.addCSourceFiles(.{
        .files = c_sources,
        .flags = &.{"-std=c11"},
        .language = .c,
    });

    return mod;
}

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});

    const editor = b.option(bool, "editor", "Build the editor UI") orelse true;
    const is_windows = target.result.os.tag == .windows;
    const qt = b.option(bool, "qt", "Build the editor UI with Qt6 (use -Dqt=false for the legacy ImGui editor)") orelse (target.result.os.tag == .linux);
    if (editor and qt and target.result.os.tag != .linux) {
        @panic("-Dqt=true is only supported on Linux for now. On Windows use -Dqt=false (the ImGui editor is the default there).");
    }
    const game_source = b.option([]const u8, "game-source", "Game project root containing game_code/source (required when -Deditor=false)") orelse null;
    if (!editor and game_source == null) {
        @panic("-Deditor=false requires -Dgame-source=<path>");
    }

    const vulkan = b.option(bool, "vulkan", "Build the Vulkan RHI backend (requires the Vulkan loader and headers)") orelse (target.result.os.tag == .linux);
    // The bones_audio Nim module is compiled by the host Nim/gcc for the host
    // target, so it only links into natively built binaries. Cross-compiled
    // targets keep the legacy C++ audio path until Nim codegen is wired there.
    const nim_audio = b.option(bool, "nim-audio", "Link the bones_audio Nim module (native builds only)") orelse target.query.isNative();
    const nim_rhi = b.option(bool, "nim-rhi", "Link the bones_rhi Nim module (native builds only)") orelse target.query.isNative();

    var cpp_sources: std.ArrayList([]const u8) = .empty;
    var c_sources: std.ArrayList([]const u8) = .empty;

    var dirs: std.ArrayList([]const u8) = .empty;
    dirs.append(b.allocator, EnginePaths.engine_src ++ "/bones") catch @panic("OOM");
    dirs.append(b.allocator, EnginePaths.engine_src ++ "/engine") catch @panic("OOM");
    dirs.append(b.allocator, EnginePaths.engine_src ++ "/windows") catch @panic("OOM");
    dirs.append(b.allocator, EnginePaths.third_party ++ "/bullet") catch @panic("OOM");
    if (editor) {
        dirs.append(b.allocator, EnginePaths.engine_src ++ "/editor") catch @panic("OOM");
        if (qt) {
            dirs.append(b.allocator, EnginePaths.engine_src ++ "/editor_qt") catch @panic("OOM");
        }
        // The ImGui editor sources still compile while panels are ported one by
        // one; they are simply not initialized when BONES_QT is set.
        dirs.append(b.allocator, EnginePaths.third_party ++ "/imgui") catch @panic("OOM");
        dirs.append(b.allocator, EnginePaths.third_party ++ "/implot") catch @panic("OOM");
        if (optimize == .debug) {
            dirs.append(b.allocator, EnginePaths.engine_src ++ "/unit_tests") catch @panic("OOM");
        }
    }
    for (dirs.items) |dir| {
        collectSources(b, b.allocator, &cpp_sources, &c_sources, dir) catch @panic("failed to list sources");
    }
    if (!editor) {
        const game_dir = b.fmt("{s}/game_code/source", .{game_source.?});
        collectSources(b, b.allocator, &cpp_sources, &c_sources, game_dir) catch @panic("failed to list game sources");
    }
    c_sources.append(b.allocator, b.dupe(EnginePaths.engine_src ++ "/gl.c")) catch @panic("OOM");
    cpp_sources.append(b.allocator, b.dupe(EnginePaths.app_src ++ "/main.cpp")) catch @panic("OOM");

    const game_include: ?[]const u8 = if (editor) null else game_source;

    // Compile-only target: validates that every source builds for a platform
    // without requiring that platform's prebuilt libraries to be linkable.
    const check_mod = createEngineModule(b, target, optimize, is_windows, editor, qt, vulkan, nim_audio, nim_rhi, game_include, cpp_sources.items, c_sources.items);
    const check = b.addLibrary(.{
        .name = "bones_engine_check",
        .root_module = check_mod,
        .linkage = .static,
    });
    const check_step = b.step("check", "Compile the engine without linking");
    check_step.dependOn(&check.step);

    const mod = createEngineModule(b, target, optimize, is_windows, editor, qt, vulkan, nim_audio, nim_rhi, game_include, cpp_sources.items, c_sources.items);
    const exe = b.addExecutable(.{
        .name = if (editor) "bones_editor" else "bones_runtime",
        .root_module = mod,
    });

    if (nim_audio or nim_rhi) {
        // bones_audio and bones_rhi are Nim: compile them together into one
        // static library (one Nim runtime) and link it into the engine. The
        // library is self-contained: the vendored dr_mp3 is compiled inside it
        // and the GL entry points are loaded by the host.
        const audio_flags = if (nim_audio) "-d:bonesWithAudio -d:bonesAudioDesktop " else "";
        const rhi_flags = if (nim_rhi) "-d:bonesWithRhi " else "";
        const nim_script = b.fmt(
            \\set -e
            \\nim c --app:staticlib --noMain --hints:off --warnings:off -d:release {s}{s}--nimcache:"$(dirname "$1")/nimcache" --path:modules/bones_audio/src --path:modules/bones_rhi/src -o:"$1" engine/nim/bones_modules.nim
        , .{ audio_flags, rhi_flags });
        const nim_cmd = b.addSystemCommand(&.{ "/bin/sh", "-c", nim_script, "sh" });
        nim_cmd.setCwd(b.path("."));
        // Cached Run steps would keep a stale library after a module source
        // change; Nim's own incremental cache makes the rerun cheap.
        nim_cmd.has_side_effects = true;
        const modules_lib = nim_cmd.addOutputFileArg("libbonesmodules.a");
        exe.root_module.addObjectFile(modules_lib);
        exe.step.dependOn(&nim_cmd.step);
    }

    if (is_windows) {
        // Link the vendored MSVC libraries by path. linkSystemLibrary() would also
        // search the host system and can pick up an incompatible ELF archive.
        const msvc_libs = [_][]const u8{
            "SDL3.lib",
            "freetype.lib",
            "assimp-vc143-mt.lib",
            "libcurl_a.lib",
            "zlibstatic.lib",
        };
        for (msvc_libs) |lib| {
            exe.root_module.addObjectFile(b.path(b.fmt("{s}/libs/x64/{s}", .{ EnginePaths.third_party, lib })));
        }
        exe.root_module.linkSystemLibrary("opengl32", .{});
        exe.root_module.linkSystemLibrary("ws2_32", .{});
        exe.root_module.linkSystemLibrary("winmm", .{});
        exe.root_module.linkSystemLibrary("crypt32", .{});
        exe.root_module.linkSystemLibrary("wldap32", .{});
        exe.root_module.linkSystemLibrary("shell32", .{});
        exe.root_module.linkSystemLibrary("ole32", .{});
        exe.root_module.linkSystemLibrary("uuid", .{});
        exe.root_module.linkSystemLibrary("user32", .{});
        exe.root_module.linkSystemLibrary("gdi32", .{});
        exe.root_module.linkSystemLibrary("advapi32", .{});
        exe.root_module.linkSystemLibrary("comdlg32", .{});
        exe.root_module.linkSystemLibrary("dbghelp", .{});
        exe.root_module.linkSystemLibrary("psapi", .{});
        exe.root_module.linkSystemLibrary("dxgi", .{});
        if (vulkan) exe.root_module.linkSystemLibrary("vulkan-1", .{});

        if (target.result.abi == .gnu) {
            // The MSVC archives record /DEFAULTLIB:MSVCRT and OLDNAMES. Zig
            // looks those up as libMSVCRT.a and libOLDNAMES.a. Empty archives
            // satisfy the file lookup; the symbols come from the MinGW CRT and
            // engine/src/windows/msvc_compat.c. The vendored libbcrypt.a next
            // to the MSVC archives provides BCryptGenRandom to curl.
            const shims = b.addWriteFiles();
            _ = shims.add("libMSVCRT.a", "!<arch>\n");
            _ = shims.add("libOLDNAMES.a", "!<arch>\n");
            exe.root_module.addLibraryPath(shims.getDirectory());
            exe.root_module.addLibraryPath(b.path(b.fmt("{s}/libs/x64", .{EnginePaths.third_party})));
        }
    } else {
        // Prefer the system libraries over the vendored archives. The vendored
        // libcurl.a was built against OpenSSL 1.1 and cannot resolve ENGINE_*
        // symbols against OpenSSL 4.
        exe.root_module.addLibraryPath(.{ .cwd_relative = "/usr/lib" });
        exe.root_module.addLibraryPath(b.path(EnginePaths.third_party ++ "/libs"));
        exe.root_module.linkSystemLibrary("SDL3", .{});
        exe.root_module.linkSystemLibrary("freetype", .{});
        exe.root_module.linkSystemLibrary("curl", .{});
        exe.root_module.linkSystemLibrary("ssl", .{});
        exe.root_module.linkSystemLibrary("crypto", .{});
        exe.root_module.linkSystemLibrary("assimp", .{});
        exe.root_module.linkSystemLibrary("dl", .{});
        exe.root_module.linkSystemLibrary("pthread", .{});
        if (vulkan) exe.root_module.linkSystemLibrary("vulkan", .{});
        // Zig's driver ignores -lstdc++; link the system C++ runtime by path.
        const libstdcpp_path = std.mem.trim(u8, b.run(&.{ "g++", "-print-file-name=libstdc++.so.6" }), " \r\n\t");
        const libgcc_s_path = std.mem.trim(u8, b.run(&.{ "g++", "-print-file-name=libgcc_s.so.1" }), " \r\n\t");
        exe.root_module.addObjectFile(.{ .cwd_relative = libstdcpp_path });
        exe.root_module.addObjectFile(.{ .cwd_relative = libgcc_s_path });
        if (editor and qt) {
            exe.root_module.linkSystemLibrary("Qt6OpenGLWidgets", .{});
            exe.root_module.linkSystemLibrary("Qt6OpenGL", .{});
            exe.root_module.linkSystemLibrary("Qt6Widgets", .{});
            exe.root_module.linkSystemLibrary("Qt6Gui", .{});
            exe.root_module.linkSystemLibrary("Qt6Core", .{});
            exe.root_module.linkSystemLibrary("GL", .{});
        }
        exe.root_module.addRPathSpecial("$ORIGIN");
        b.installFile("third_party/libs/libassimp.so.5.4.3", "bin/libassimp.so.5");
    }

    b.installArtifact(exe);

    // Public C ABI header, for hosts and future plugins.
    b.installFile(b.fmt("{s}/bones/api.h", .{EnginePaths.engine_src}), "include/bones/api.h");

    // Assets are loaded relative to the executable.
    const assets = [_][]const u8{ "engine_assets", "public_engine_assets", "icons", "vscodeSample", "plugins" };
    for (assets) |asset| {
        b.installDirectory(.{
            .source_dir = b.path(b.fmt("{s}/{s}", .{ EnginePaths.app_assets, asset })),
            .install_dir = .bin,
            .install_subdir = asset,
        });
    }
    b.installFile(b.fmt("{s}/Roboto Regular.ttf", .{EnginePaths.app_res}), "bin/Roboto Regular.ttf");

    // SPIR-V used by the Vulkan renderer contract test.
    const test_shaders = [_][]const u8{ "triangle.vert.spv", "triangle.frag.spv", "quad.vert.spv", "quad.frag.spv" };
    for (test_shaders) |shader| {
        b.installFile(b.fmt("tests/shaders/{s}", .{shader}), b.fmt("bin/test_shaders/{s}", .{shader}));
    }

    if (is_windows) {
        const dlls = [_][]const u8{ "SDL3.dll", "freetype.dll", "assimp-vc143-mt.dll" };
        for (dlls) |dll| {
            b.installFile(b.fmt("{s}/libs/x64/{s}", .{ EnginePaths.third_party, dll }), b.fmt("bin/{s}", .{dll}));
        }
    }

    const run_step = b.step("run", "Run the engine/editor");
    const run_cmd = b.addRunArtifact(exe);
    run_cmd.step.dependOn(b.getInstallStep());
    run_cmd.addPassthruArgs();
    run_step.dependOn(&run_cmd.step);
}
