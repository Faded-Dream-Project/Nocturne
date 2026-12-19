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
