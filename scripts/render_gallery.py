#!/usr/bin/env python3
"""Render the bundled examples to animated GIFs with ShaderTool's own headless renderer.

Every frame comes from the real preview code paths (`ShaderTool --render`): the raster QVulkanWindow
pipeline or the ray-tracing pipeline (vkCmdTraceRaysKHR). Mesh examples are rendered on
models/bunny.obj. Needs a display (e.g. `Xvfb :99 & export DISPLAY=:99`), a Vulkan driver (Mesa
lavapipe works, including ray tracing), dxc, ffmpeg and optionally gifsicle.

    python3 scripts/render_gallery.py [--build build] [--only fur,mesh_glass]
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXAMPLES = os.path.join(ROOT, "resources", "examples")
OUT_DIR = os.path.join(ROOT, "docs", "gallery")

# (example json, title, uses bunny mesh, extra render args)
TURN = ["--orbit", "157"]   # bundled orbit cameras use yaw = drag_accum_x * 0.01 -> one turn per 4 s
MESH = ["--size", "360x270", "--seconds", "4", "--fps", "12"] + TURN
FLAT = ["--size", "320x240", "--seconds", "3", "--fps", "12"]

GALLERY = [
    ("Ray tracing (bunny)", [
        ("rt/mesh_shadows_reflections", "RT: shadows & reflections", True, MESH),
        ("rt/mesh_glass", "RT: glass refraction", True, MESH),
    ]),
    ("Fur & lighting (bunny)", [
        ("lighting/fur", "Fur (shell texturing)", True, MESH),
        ("lighting/phong", "Phong", True, MESH),
        ("lighting/toon", "Toon / cel + outline", True, MESH),
        ("lighting/rim_light", "Rim light", True, MESH),
        ("lighting/matcap", "Matcap", True, MESH),
        ("lighting/normals", "Normals", True, MESH),
        ("lighting/wireframe", "Wireframe", True, MESH),
        ("lighting/multi_light", "Multi-light", True, MESH),
        ("lighting/orbit_light", "Orbiting light", True, MESH),
        ("lighting/dynamic_point_light", "Dynamic point light", True, MESH),
    ]),
    ("Tessellation (bunny)", [
        ("tessellation/displacement", "Displacement", True, MESH),
        ("tessellation/pn_triangles", "PN-triangles", True, MESH),
        ("tessellation/adaptive_lod", "Adaptive LOD", True, MESH),
    ]),
    ("Ray tracing (built-in scene)", [
        ("rt/procedural_geo", "Procedural sphere (intersection shader)", False, FLAT),
        ("rt/anyhit_transparency", "Any-hit transparency", False, FLAT),
        ("rt/reflections", "Reflections", False, FLAT),
    ]),
    ("Effects", [
        ("effects/fire", "Fire", False, FLAT),
        ("effects/plasma", "Plasma", False, FLAT),
        ("effects/water_ripples", "Water ripples", False, FLAT),
        ("effects/starfield", "Starfield", False, FLAT),
        ("effects/aurora", "Aurora", False, FLAT),
        ("effects/lava_lamp", "Lava lamp", False, FLAT),
    ]),
    ("Patterns", [
        ("patterns/sdf_raymarch", "SDF raymarching", False, FLAT),
        ("patterns/mandelbrot", "Mandelbrot", False, FLAT),
        ("patterns/voronoi", "Voronoi", False, FLAT),
        ("patterns/truchet", "Truchet", False, FLAT),
        ("patterns/kaleidoscope", "Kaleidoscope", False, FLAT),
        ("patterns/moire", "Moiré", False, FLAT),
    ]),
    ("Post-processing & blending", [
        ("postprocess/crt", "CRT", False, FLAT),
        ("postprocess/glitch", "Glitch", False, FLAT),
        ("postprocess/chromatic_aberration", "Chromatic aberration", False, FLAT),
        ("postprocess/pixelation", "Pixelation", False, FLAT),
        ("blend/additive_glow", "Additive glow", False, FLAT),
        ("blend/transparent_layers", "Transparent layers", False, FLAT),
    ]),
]


def slug(example):
    return example.replace("/", "_")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=os.path.join(ROOT, "build"), help="CMake build dir with ShaderTool")
    ap.add_argument("--only", default="", help="comma-separated example slugs or names to render")
    ap.add_argument("--no-markdown", action="store_true", help="do not rewrite docs/GALLERY.md")
    args = ap.parse_args()

    exe = os.path.join(args.build, "ShaderTool")
    if not os.path.exists(exe):
        sys.exit(f"ShaderTool not found at {exe}")
    only = {s.strip() for s in args.only.split(",") if s.strip()}
    os.makedirs(OUT_DIR, exist_ok=True)
    gifsicle = shutil.which("gifsicle")

    with tempfile.TemporaryDirectory() as work:
        shutil.copy(os.path.join(ROOT, "models", "bunny.obj"), os.path.join(work, "bunny.obj"))
        for _, entries in GALLERY:
            for example, title, mesh, extra in entries:
                s = slug(example)
                if only and s not in only and example.split("/")[-1] not in only:
                    continue
                with open(os.path.join(EXAMPLES, example + ".json")) as f:
                    project = json.load(f)
                if mesh:
                    project["meshPath"] = "bunny.obj"
                proj_path = os.path.join(work, s + ".json")
                with open(proj_path, "w") as f:
                    json.dump(project, f)
                out = os.path.join(OUT_DIR, s + ".gif")
                cmd = [exe, "--render", proj_path, "--out", out] + extra
                r = subprocess.run(cmd, capture_output=True, text=True)
                if r.returncode != 0:
                    print(f"FAILED {example}:\n{r.stderr}", file=sys.stderr)
                    sys.exit(1)
                if gifsicle:
                    subprocess.run([gifsicle, "-b", "-O3", "--lossy=40", "--colors", "160", out], check=True)
                print(f"{example:40s} {os.path.getsize(out) / 1024:7.0f} KiB", flush=True)

    if not args.no_markdown:
        write_markdown()


def write_markdown():
    lines = [
        "# ShaderTool gallery",
        "",
        "Every animation below was rendered by ShaderTool itself from the bundled examples "
        "(**Examples** menu), using the headless renderer: `ShaderTool --render <project.json> --out <file.gif>`. "
        "Mesh examples use the [Stanford bunny](../models/README.md) with a simulated mouse drag "
        "orbiting the camera. Regenerate with `python3 scripts/render_gallery.py` "
        "(see the script header for requirements).",
        "",
        "These renders were produced in software (Mesa lavapipe), including the ray-tracing ones, which use "
        "`VK_KHR_ray_tracing_pipeline` exactly as on a GPU.",
        "",
    ]
    for section, entries in GALLERY:
        lines += [f"## {section}", "", "<table>"]
        row = []
        for example, title, _, _ in entries:
            s = slug(example)
            row.append(f'<td align="center"><img src="gallery/{s}.gif" width="270" alt="{title}"><br>'
                       f'<sub><b>{title}</b><br><code>{example}.json</code></sub></td>')
            if len(row) == 3:
                lines.append("<tr>" + "".join(row) + "</tr>")
                row = []
        if row:
            lines.append("<tr>" + "".join(row) + "</tr>")
        lines += ["</table>", ""]
    with open(os.path.join(ROOT, "docs", "GALLERY.md"), "w") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    main()
