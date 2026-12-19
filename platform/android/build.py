"""Build the native library and package an APK using the Android SDK."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import zipfile


def run(*args):
    subprocess.run(args, check=True)


def find_ndk(sdk):
    # Debian's alternative selects the active NDK when multiple releases exist.
    system = Path("/usr/lib/android-ndk")
    if sdk == Path("/usr/lib/android-sdk") and system.is_dir():
        return system
    # Standard SDK Manager installations keep versioned NDKs side by side.
    versions = [path for path in (sdk / "ndk").glob("*")
                if all(part.isdigit() for part in path.name.split("."))
                and (path / "build/cmake/android.toolchain.cmake").is_file()]
    return max(versions, key=lambda p: tuple(map(int, p.name.split("."))), default=None)


def debug_keystore(root):
    # Signing identity must survive "make clean" and directory layout changes.
    key = Path.home() / ".android" / "nocturne-debug.keystore"
    key.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    legacy = root / "build-android/debug.keystore"
    if not key.exists() and legacy.is_file():
        with legacy.open("rb") as source, key.open("xb") as dest:
            key.chmod(0o600)
            shutil.copyfileobj(source, dest)
    if not key.exists():
        run("keytool", "-genkeypair", "-keystore", key, "-alias", "androiddebugkey",
            "-storepass", "android", "-keypass", "android", "-keyalg", "RSA",
            "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US")
        key.chmod(0o600)
    return key


def main():
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=root / "examples/19_touch.c")
    parser.add_argument("--abi", choices=["arm64-v8a", "x86_64", "armeabi-v7a"], default="arm64-v8a")
    parser.add_argument("--sdk", type=Path, default=os.getenv("ANDROID_HOME") or
                        os.getenv("ANDROID_SDK_ROOT") or "/usr/lib/android-sdk")
    parser.add_argument("--ndk", type=Path, default=os.getenv("ANDROID_NDK_HOME") or
                        os.getenv("ANDROID_NDK_ROOT") or None)
    parser.add_argument("--tools", default="35.0.0")
    parser.add_argument("--debug-sign", action="store_true",
                        help="also sign an installable local build with a development key")
    args = parser.parse_args()
    sdk = args.sdk.expanduser().resolve()
    tools = sdk / "build-tools" / args.tools
    platform = sdk / "platforms/android-35/android.jar"
    if not platform.is_file():
        parser.error(f"Missing {platform}. Install Android Platform 35 or supply --sdk.")
    ndk = args.ndk or find_ndk(sdk)
    if not ndk:
        parser.error("Install an Android NDK or supply --ndk.")
    toolchain = ndk.expanduser().resolve() / "build/cmake/android.toolchain.cmake"
    if not toolchain.is_file():
        parser.error(f"Missing {toolchain}. Check --ndk or ANDROID_NDK_HOME.")
    required = ["cmake", "ninja", tools / "aapt2", tools / "zipalign"]
    if args.debug_sign:
        required.extend(["java", "keytool", tools / "apksigner"])
    for program in required:
        if not shutil.which(str(program)):
            parser.error(f"Missing executable: {program}")
    game = args.game.resolve()
    out = root / "build/internal/android" / args.abi
    output = root / "build/android"
    if game.parent == root / "examples":
        output /= "examples"
    output.mkdir(parents=True, exist_ok=True)
    name = f"{game.stem}-{args.abi}"
    # A cached compiler can survive a change to CMAKE_TOOLCHAIN_FILE.
    cache = out / "CMakeCache.txt"
    configure = ["cmake"]
    if cache.is_file():
        for line in cache.read_text().splitlines():
            if line.startswith("CMAKE_TOOLCHAIN_FILE:") and line.partition("=")[2] != str(toolchain):
                configure.append("--fresh")
                break
    print(f"Android SDK: {sdk}\nAndroid NDK: {toolchain.parents[2]}", flush=True)
    run(*configure, "-S", root, "-B", out, "-G", "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        "-DANDROID_PLATFORM=android-24", f"-DANDROID_ABI={args.abi}",
        f"-DNOCTURNE_GAME={game}", "-DCMAKE_BUILD_TYPE=Release")
    run("cmake", "--build", out, "--target", "nocturne_game", "--parallel", "3")
    unaligned = out / "unaligned.apk"
    run(tools / "aapt2", "link", "-I", platform,
        "--manifest", root / "platform/android/AndroidManifest.xml", "-o", unaligned)
    with zipfile.ZipFile(unaligned, "a", compression=zipfile.ZIP_DEFLATED) as apk:
        apk.write(out / "libnocturne_game.so", f"lib/{args.abi}/libnocturne_game.so")
    unsigned = out / "unsigned.apk" if args.debug_sign else output / f"{name}-unsigned.apk"
    run(tools / "zipalign", "-f", "4", unaligned, unsigned)
    unaligned.unlink()
    if args.debug_sign:
        key = debug_keystore(root)
        signed = output / f"{name}-debug.apk"
        run(tools / "apksigner", "sign", "--ks", key, "--ks-key-alias", "androiddebugkey",
            "--ks-pass", "pass:android", "--v4-signing-enabled", "false", "--out", signed, unsigned)
        unsigned.unlink()
        print(signed)
    else:
        print(unsigned)


if __name__ == "__main__":
    main()
