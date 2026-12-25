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

/// Build one of the Zig core modules under engine/zig as a static library that
/// the engine links. Zig cross-compiles these, so they work on every target.
fn addZigCoreLibrary(
    b: *std.Build,
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.OptimizeMode,
    name: []const u8,
    source: []const u8,
) *std.Build.Step.Compile {
    const lib_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .root_source_file = b.path(source),
        .link_libc = true,
    });
    return b.addLibrary(.{
        .name = name,
        .root_module = lib_mod,
        .linkage = .static,
    });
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

const NimCrossSources = struct {
    c_files: []const []const u8,
    include_paths: []const std.Build.LazyPath,
    with_audio: bool,
};

/// The Nim installation's lib directory contains nimbase.h, which every
/// generated C file includes.
fn getNimLibPath(b: *std.Build) []const u8 {
    const output = b.run(&.{ "nim", "dump", "--dump.format:json", "engine/nim/bones_modules.nim" });
    const parsed = std.json.parseFromSlice(std.json.Value, b.allocator, output, .{}) catch
        @panic("failed to parse the Nim configuration dump");
    const libpath = parsed.value.object.get("libpath") orelse
        @panic("the Nim configuration dump has no libpath");
    return b.dupe(libpath.string);
}

/// Generate the C code of the Nim modules for a cross-compiled Windows target
/// at configure time and return the generated C files. Nim writes one C file
/// per module into the nimcache; Zig compiles and links them with the rest of
/// the engine, so the target does not need a Nim toolchain of its own.
fn generateNimCrossSources(
    b: *std.Build,
    target: std.Build.ResolvedTarget,
    nim_audio: bool,
    nim_rhi: bool,
) NimCrossSources {
    const target_name = b.fmt("{s}-{s}", .{ @tagName(target.result.cpu.arch), @tagName(target.result.os.tag) });
    const nimcache_rel = b.fmt(".zig-cache/nim-cross/{s}", .{target_name});
    const nimcache_abs = b.pathResolve(&.{nimcache_rel});

    // The generated files are inputs of the configure step, but the module
    // sources are not tracked by the build graph; always re-run the configure
    // step so a changed module cannot keep stale C.
    b.graph.poisonCache();

    // Regenerate from scratch so C files of removed modules cannot linger.
    std.Io.Dir.cwd().deleteTree(b.graph.io, nimcache_abs) catch {};
    std.Io.Dir.cwd().createDirPath(b.graph.io, nimcache_abs) catch
        @panic("failed to create the Nim cross-compilation output directory");

    // --compileOnly stops after the C codegen (Nim 2.4 does not invoke the C
    // compiler), so the host Nim only has to know the target, not its toolchain.
    var nim_args: std.ArrayList([]const u8) = .empty;
    nim_args.appendSlice(b.allocator, &.{
        "nim",                            "c",
        "--compileOnly",                  "--noMain",
        "--app:staticlib",                "--os:windows",
        "--cpu:amd64",                    "--cc:gcc",
        "-d:release",                     "--hints:off",
        "--warnings:off",                 b.fmt("--nimcache:{s}", .{nimcache_abs}),
        "--path:modules/bones_audio/src", "--path:modules/bones_rhi/src",
    }) catch @panic("OOM");
    if (nim_audio) {
        nim_args.appendSlice(b.allocator, &.{ "-d:bonesWithAudio", "-d:bonesAudioDesktop" }) catch @panic("OOM");
    }
    if (nim_rhi) {
        nim_args.append(b.allocator, "-d:bonesWithRhi") catch @panic("OOM");
    }
    nim_args.append(b.allocator, "engine/nim/bones_modules.nim") catch @panic("OOM");
    _ = b.run(nim_args.items);

    var c_files: std.ArrayList([]const u8) = .empty;
    {
        var dir = std.Io.Dir.cwd().openDir(b.graph.io, nimcache_abs, .{ .iterate = true }) catch
            @panic("failed to open the Nim cross-compilation output directory");
        defer dir.close(b.graph.io);
        var walker = dir.walk(b.allocator) catch
            @panic("failed to walk the Nim cross-compilation output directory");
        defer walker.deinit();
        while (true) {
            const entry = walker.next(b.graph.io) catch
                @panic("failed to walk the Nim cross-compilation output directory") orelse break;
            if (entry.kind != .file) continue;
            if (!std.mem.eql(u8, std.fs.path.extension(entry.path), ".c")) continue;
            c_files.append(b.allocator, b.fmt("{s}/{s}", .{ nimcache_rel, entry.path })) catch @panic("OOM");
        }
    }
    if (c_files.items.len == 0) {
        @panic("the Nim cross-compilation did not generate any C file");
    }

    const include_paths = b.allocator.alloc(std.Build.LazyPath, 3) catch @panic("OOM");
    include_paths[0] = .{ .cwd_relative = getNimLibPath(b) };
    include_paths[1] = b.path("engine/nim/cross_headers");
    include_paths[2] = b.path("modules/bones_audio/tools/spu_bench/common");

    return .{
        .c_files = c_files.items,
        .include_paths = include_paths,
        .with_audio = nim_audio,
    };
}

fn addNimCrossSources(mod: *std.Build.Module, sources: NimCrossSources) void {
    for (sources.include_paths) |include_path| {
        mod.addIncludePath(include_path);
    }
    mod.addCSourceFiles(.{
        .files = sources.c_files,
        .flags = &.{ "-std=c11", "-fno-strict-aliasing", "-mno-ms-bitfields", "-Wno-everything" },
    });
    if (sources.with_audio) {
        // The {.compile.} pragma of audio_mp3.nim is handled by Nim's own C
        // driver, which is not used here; compile the vendored decoder directly.
        mod.addCSourceFiles(.{
            .files = &.{"modules/bones_audio/tools/spu_bench/common/dr_mp3.c"},
            .flags = &.{ "-std=c11", "-fno-strict-aliasing", "-Wno-everything" },
        });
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
    root_source: ?[]const u8,
    cpp_sources: []const []const u8,
    c_sources: []const []const u8,
) *std.Build.Module {
    const use_system_libstdcpp = !is_windows;

    const mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .root_source_file = if (root_source) |path| b.path(path) else null,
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
    // The filesystem core is Zig (engine/zig/fs.zig) and the C++ classes
    // delegate to its C ABI. Zig cross-compiles, so this is enabled on every
    // target; the library is linked into the executable below.
    mod.addCMacro("BONES_ZIG_FS", "1");
    // Same for the input state machine (engine/zig/inputs.zig).
    mod.addCMacro("BONES_ZIG_INPUTS", "1");
    // And the time and tool helpers (engine/zig/time.zig, tools.zig).
    mod.addCMacro("BONES_ZIG_TIME", "1");
    mod.addCMacro("BONES_ZIG_TOOLS", "1");
    // The GameObject hierarchy bookkeeping (engine/zig/game_object.zig).
    mod.addCMacro("BONES_ZIG_GO", "1");
    // The debug log core (engine/zig/debug.zig).
    mod.addCMacro("BONES_ZIG_DEBUG", "1");
    // Scene bookkeeping (engine/zig/scene.zig).
    mod.addCMacro("BONES_ZIG_SCENE", "1");
    // Component and gameplay state bookkeeping (engine/zig/gameplay.zig).
    mod.addCMacro("BONES_ZIG_GAMEPLAY", "1");
    // Transform math and hierarchy (engine/zig/transform.zig).
    mod.addCMacro("BONES_ZIG_TRANSFORM", "1");
    // Leaf algorithms (engine/zig/noise.zig, pathfinding.zig, world_partitionner.zig).
    mod.addCMacro("BONES_ZIG_NOISE", "1");
    mod.addCMacro("BONES_ZIG_PATHFINDING", "1");
    mod.addCMacro("BONES_ZIG_WORLD_PARTITION", "1");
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
    // Native builds compile the Nim modules with the host Nim into a static
    // library. Windows cross builds generate the C with the host Nim and let
    // Zig compile it, when Nim is available (see generateNimCrossSources).
    const is_native_target = target.query.isNative();
    const nim_cross_supported = target.result.os.tag == .windows and target.result.cpu.arch == .x86_64;
    const nim_available = if (!is_native_target and nim_cross_supported)
        b.findProgram(.{ .names = &.{"nim"} }) != null
    else
        false;
    const nim_audio = b.option(bool, "nim-audio", "Link the bones_audio Nim module (native or Windows cross builds)") orelse (is_native_target or (nim_cross_supported and nim_available));
    const nim_rhi = b.option(bool, "nim-rhi", "Link the bones_rhi Nim module (native or Windows cross builds)") orelse (is_native_target or (nim_cross_supported and nim_available));
    if (!is_native_target and !nim_cross_supported and (nim_audio or nim_rhi)) {
        @panic("Nim cross-codegen is only wired for x86_64-windows targets; pass -Dnim-audio=false -Dnim-rhi=false (the legacy C++ modules are used)");
    }
    const nim_cross = !is_native_target and nim_cross_supported and (nim_audio or nim_rhi);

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
    // Entry shim: the CRT runs the C++ constructors and calls this main, which
    // forwards to bones_main in main.zig.
    cpp_sources.append(b.allocator, b.dupe(EnginePaths.app_src ++ "/main.cpp")) catch @panic("OOM");

    const game_include: ?[]const u8 = if (editor) null else game_source;

    const nim_cross_sources: ?NimCrossSources = if (nim_cross)
        generateNimCrossSources(b, target, nim_audio, nim_rhi)
    else
        null;

    // Compile-only target: validates that every source builds for a platform
    // without requiring that platform's prebuilt libraries to be linkable.
    const check_mod = createEngineModule(b, target, optimize, is_windows, editor, qt, vulkan, nim_audio, nim_rhi, game_include, null, cpp_sources.items, c_sources.items);
    if (nim_cross_sources) |sources| addNimCrossSources(check_mod, sources);
    const check = b.addLibrary(.{
        .name = "bones_engine_check",
        .root_module = check_mod,
        .linkage = .static,
    });
    const check_step = b.step("check", "Compile the engine without linking");
    check_step.dependOn(&check.step);

    const mod = createEngineModule(b, target, optimize, is_windows, editor, qt, vulkan, nim_audio, nim_rhi, game_include, null, cpp_sources.items, c_sources.items);
    if (nim_cross_sources) |sources| addNimCrossSources(mod, sources);

    // Generate the Zig bindings of the public C ABI from its header, so the Zig
    // entry point consumes exactly what the C/C++ engine exports.
    const api_translate = b.addTranslateC(.{
        .root_source_file = b.path(EnginePaths.engine_src ++ "/bones/api.h"),
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    api_translate.addIncludePath(b.path(EnginePaths.engine_src));

    // The program logic (bones_main) is Zig, compiled as a static library: a
    // library has no entry point, so Zig's start code does not take over. The
    // C++ shim in app/src/main.cpp stays as the entry so the C library startup
    // runs the C++ global constructors first.
    const app_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .root_source_file = b.path(EnginePaths.app_src ++ "/main.zig"),
        .link_libc = true,
    });
    app_mod.addImport("bones_api", api_translate.createModule());
    const app_lib = b.addLibrary(.{
        .name = "bones_app",
        .root_module = app_mod,
        .linkage = .static,
    });

    const exe = b.addExecutable(.{
        .name = if (editor) "bones_editor" else "bones_runtime",
        .root_module = mod,
    });
    exe.root_module.linkLibrary(app_lib);

    // Filesystem and input cores in Zig, linked into the engine (see the
    // BONES_ZIG_* macros in createEngineModule).
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_fs", "engine/zig/fs.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_inputs", "engine/zig/inputs.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_time", "engine/zig/time.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_tools", "engine/zig/tools.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_game_object", "engine/zig/game_object.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_debug", "engine/zig/debug.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_scene", "engine/zig/scene.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_gameplay", "engine/zig/gameplay.zig"));
    // transform imports math.zig; do not also link the math library, or both
    // archives would carry the same exported symbols.
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_transform", "engine/zig/transform.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_noise", "engine/zig/noise.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_pathfinding", "engine/zig/pathfinding.zig"));
    exe.root_module.linkLibrary(addZigCoreLibrary(b, target, optimize, "bones_zig_world_partitionner", "engine/zig/world_partitionner.zig"));

    if (is_native_target and (nim_audio or nim_rhi)) {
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
        exe.root_module.linkSystemLibrary("dsound", .{});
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

    // Unit tests of every Zig module under engine/zig (math, fs, ...). The
    // directory is walked at configure time, like the source directories.
    const zig_tests = b.step("zig-tests", "Run the Zig unit tests of engine/zig");
    {
        const io = b.graph.io;
        var dir = std.Io.Dir.cwd().openDir(io, "engine/zig", .{ .iterate = true }) catch @panic("engine/zig is missing");
        defer dir.close(io);
        var it = dir.iterate();
        while (it.next(io) catch @panic("failed to list engine/zig")) |entry| {
            if (entry.kind != .file) continue;
            if (!std.mem.endsWith(u8, entry.name, ".zig")) continue;
            // Generated data modules are imported by the tests, not roots.
            if (std.mem.endsWith(u8, entry.name, "_golden.zig")) continue;
            const test_mod = b.createModule(.{
                .target = target,
                .optimize = optimize,
                .root_source_file = b.path(b.fmt("engine/zig/{s}", .{entry.name})),
                .link_libc = true,
            });
            const test_step = b.addTest(.{ .root_module = test_mod });
            const run_test = b.addRunArtifact(test_step);
            zig_tests.dependOn(&run_test.step);
        }
    }
}
