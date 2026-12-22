#!/usr/bin/env python3
"""Generate the {vulkan} shader sections and their SPIR-V blobs.

The {vulkan} sections are derived once from the {pc} sections (same maths,
Vulkan-compatible GLSL) and then kept in the .shader files. The SPIR-V blobs
are regenerated on every run and embedded in
engine/src/engine/graphics/shader/shader_vulkan_data.{h,cpp}.

Command used for each stage:
    glslc --target-env=vulkan1.2 -fshader-stage=<vert|frag> <file> -o <file>.spv
"""
import pathlib
import re
import struct
import subprocess
import sys
import tempfile

REPO = pathlib.Path(__file__).resolve().parents[2]
SHADER_DIR = REPO / "app/assets/public_engine_assets/shaders"
OUT_DIR = REPO / "engine/src/engine/graphics/shader"
SHADERS = ["standard.shader", "unlit.shader"]
SPIRV_MAGIC = 0x07230203

TAG_RE = re.compile(r"^//-+\s*\{(\w+)\}\s*$")


def parse_sections(text):
    """Return {(tag, inner_tag): code} for the //---- {tag} markers."""
    sections = {}
    current_platform = None
    current_stage = None
    buffer = []
    for line in text.splitlines(keepends=True):
        match = TAG_RE.match(line.strip())
        if match:
            tag = match.group(1)
            if tag in ("pc", "ps3", "vulkan"):
                if current_platform and current_stage:
                    sections[(current_platform, current_stage)] = "".join(buffer)
                current_platform = tag
                current_stage = None
                buffer = []
            else:
                if current_platform and current_stage:
                    sections[(current_platform, current_stage)] = "".join(buffer)
                current_stage = tag
                buffer = []
            continue
        buffer.append(line)
    if current_platform and current_stage:
        sections[(current_platform, current_stage)] = "".join(buffer)
    return sections


def to_vulkan(code, is_fragment):
    """Rewrite a {pc} stage as Vulkan-compatible GLSL."""
    code = code.replace("#version 330", "#version 450", 1)
    code = code.replace("layout(std140) uniform LightBlock",
                        "layout(std140, binding = 0) uniform LightBlock")
    code = code.replace("layout(std140) uniform FrameUniforms",
                        "layout(std140, binding = 1) uniform FrameUniforms")
    code = code.replace("uniform sampler2D diffuse;",
                        "layout(binding = 2) uniform sampler2D diffuse;")
    if is_fragment:
        code = code.replace("gl_FragColor", "FragColor")
        # Declare the fragment output right after the #version line.
        lines = code.splitlines(keepends=True)
        for i, line in enumerate(lines):
            if line.startswith("#version"):
                lines.insert(i + 1, "\nlayout(location = 0) out vec4 FragColor;\n")
                break
        code = "".join(lines)
    return code


def add_varying_locations(vertex, fragment):
    """Vulkan SPIR-V needs an explicit location on every stage interface."""
    locations = {}

    def collect(code, keyword):
        for match in re.finditer(rf"^{keyword} (\w+) (\w+);", code, re.MULTILINE):
            locations.setdefault(match.group(2), len(locations))

    collect(vertex, "out")
    collect(fragment, "in")

    def apply(code, keyword):
        def repl(match):
            return f"layout(location = {locations[match.group(2)]}) {keyword} {match.group(1)} {match.group(2)};"
        return re.sub(rf"^{keyword} (\w+) (\w+);", repl, code, flags=re.MULTILINE)

    return apply(vertex, "out"), apply(fragment, "in")


def write_vulkan_section(path, sections):
    text = path.read_text(encoding="utf-8")
    vertex = sections[("vulkan", "vertex")]
    fragment = sections[("vulkan", "fragment")]
    block = ("//-------------- {vulkan}\n"
             "//-------------- {vertex}\n\n"
             f"{vertex}\n"
             "//-------------- {fragment}\n\n"
             f"{fragment}\n")
    # Drop an existing Vulkan section, then append the fresh one.
    existing = re.search(r"//-+\s*\{vulkan\}\s*$", text, re.MULTILINE)
    if existing:
        text = text[:existing.start()]
    path.write_text(text.rstrip() + "\n\n" + block, encoding="utf-8")


def compile_spirv(name, stage, code):
    suffix = ".vert" if stage == "vertex" else ".frag"
    with tempfile.TemporaryDirectory() as tmp:
        source = pathlib.Path(tmp) / (name + suffix)
        output = pathlib.Path(tmp) / (name + ".spv")
        source.write_text(code, encoding="utf-8")
        subprocess.run(["glslc", "--target-env=vulkan1.2",
                        "-fshader-stage=" + ("vert" if stage == "vertex" else "frag"),
                        str(source), "-o", str(output)], check=True)
        blob = output.read_bytes()
    words = struct.unpack("<%dI" % (len(blob) // 4), blob)
    assert words and words[0] == SPIRV_MAGIC, f"{name}{suffix}: not SPIR-V"
    return words


def main():
    if subprocess.run(["sh", "-c", "command -v glslc"], capture_output=True).returncode != 0:
        sys.exit("glslc not found")

    blobs = {}
    for shader_name in SHADERS:
        path = SHADER_DIR / shader_name
        sections = parse_sections(path.read_text(encoding="utf-8"))

        # Always derive from {pc}: the Vulkan section is generated data and
        # must not drift from the desktop shader.
        vulkan_vertex = to_vulkan(sections[("pc", "vertex")], False)
        vulkan_fragment = to_vulkan(sections[("pc", "fragment")], True)
        vulkan_vertex, vulkan_fragment = add_varying_locations(vulkan_vertex, vulkan_fragment)
        sections[("vulkan", "vertex")] = vulkan_vertex
        sections[("vulkan", "fragment")] = vulkan_fragment
        write_vulkan_section(path, sections)
        print(f"{shader_name}: regenerated the {{vulkan}} section")

        base = path.stem.split(".")[0]
        blobs[base + "_vertex"] = compile_spirv(base, "vertex", vulkan_vertex)
        blobs[base + "_fragment"] = compile_spirv(base, "fragment", vulkan_fragment)
        print(f"{shader_name}: {len(blobs[base + '_vertex'])} + {len(blobs[base + '_fragment'])} SPIR-V words")

    header = ["// Generated by engine/tools/gen_vulkan_shaders.py - do not edit.",
              "#pragma once", "", "#include <cstddef>", "#include <cstdint>", "",
              "namespace ShaderVulkanData", "{"]
    source = ["// Generated by engine/tools/gen_vulkan_shaders.py - do not edit.",
              '#include "shader_vulkan_data.h"', "", "namespace ShaderVulkanData", "{"]
    for name, words in blobs.items():
        header.append(f"\textern const uint32_t {name}[];")
        header.append(f"\textern const size_t {name}Size;")
        source.append(f"\tconst uint32_t {name}[] = {{")
        for i in range(0, len(words), 8):
            source.append("\t\t" + ", ".join(f"0x{word:08x}u" for word in words[i:i + 8]) + ",")
        source.append("\t};")
        source.append(f"\tconst size_t {name}Size = sizeof({name});")
    header.append("}")
    source.append("}")
    (OUT_DIR / "shader_vulkan_data.h").write_text("\n".join(header) + "\n", encoding="utf-8")
    (OUT_DIR / "shader_vulkan_data.cpp").write_text("\n".join(source) + "\n", encoding="utf-8")
    print("wrote shader_vulkan_data.h/.cpp")


if __name__ == "__main__":
    main()
