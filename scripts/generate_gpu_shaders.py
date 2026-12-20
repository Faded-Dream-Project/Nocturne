"""Rebuild native shader headers with the pinned sokol-shdc on PATH."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
compiler = os.getenv("SOKOL_SHDC", "sokol-shdc")
languages = "spirv_vk:hlsl5:metal_macos:metal_ios:metal_sim"


def compile_shader(source, target, *options):
    subprocess.run([compiler, "-i", source, "-o", target, "-l", languages,
                    "--no-log-cmdline", *options], cwd=root, check=True)


compile_shader("platform/gpu/draw.glsl", "platform/gpu/draw.glsl.h", "--ifdef")
with tempfile.TemporaryDirectory() as tmp:
    prefix = Path(tmp) / "shader"
    compile_shader("examples/tint.glsl", prefix, "-f", "bare")
    arrays = ["// Generated from examples/tint.glsl by scripts/generate_gpu_shaders.py"]
    for backend, language in [("VULKAN", "spirv_vk"), ("D3D11", "hlsl5"), ("METAL", "metal_macos")]:
        file, = Path(tmp).glob(f"shader_tint_{language}_fragment*")
        if backend == "METAL":
            for variant in Path(tmp).glob("shader_tint_metal_*_fragment*"):
                if variant.read_bytes() != file.read_bytes():
                    raise ValueError("Metal targets need separate tint variants")
        data = file.read_bytes()
        arrays.extend([f"#ifdef NC_BACKEND_{backend}", "static const unsigned char tint_fragment[] = {"])
        for i in range(0, len(data), 16):
            arrays.append("    " + ", ".join(f"0x{x:02x}" for x in data[i:i+16]) + ",")
        arrays.extend(["};", "#endif"])
    (root / "examples/tint.glsl.h").write_text("\n".join(arrays) + "\n")

# Keep the GL sprite, distance-field and SSAO implementations in sync.
import json
source = (root / "platform/gpu/draw.glsl").read_text()
shared = source[source.index("vec4 spriteEffect("):source.index("// End shared 2D effects.")]
fragment = """uniform sampler2D uTexture;
uniform sampler2D uAux;
uniform vec4 fxParams, fxAmbient, fxLights[8], fxColors[8];
varying vec2 vUV;
varying vec4 vColor;
vec4 baseAt(vec2 uv) { return texture2D(uTexture,uv); }
vec3 auxAt(vec2 uv) { return texture2D(uAux,uv).rgb; }
""" + shared + "void main() { gl_FragColor=spriteEffect(vUV,vColor); }\n"
(root / "src/nc_effects.glsl.h").write_text(
    "// Generated from platform/gpu/draw.glsl\nstatic const char *nc__effect_fs =\n" +
    "\n".join("    " + json.dumps(line) for line in fragment.splitlines(True)) + ";\n")
