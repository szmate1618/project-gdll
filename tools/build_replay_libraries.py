"""Build the small, shared FFmpeg runtime used by the OpenGL clients on a Linux host."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile


SOURCES = {
    "ffmpeg-7.1.6.tar.xz": ("https://ffmpeg.org/releases/ffmpeg-7.1.6.tar.xz",
                            "d1406dea139dba8b99409d78222272fe25fe30cc5dad7e11c70874f45e4ed17f"),
    "openh264-2.6.0.tar.gz": ("https://codeload.github.com/cisco/openh264/tar.gz/refs/tags/v2.6.0",
                              "558544ad358283a7ab2930d69a9ceddf913f4a51ee9bf1bfb9e377322af81a69"),
    "nv-codec-headers-12.1.14.0.tar.gz": (
        "https://codeload.github.com/FFmpeg/nv-codec-headers/tar.gz/refs/tags/n12.1.14.0",
        "2fefaa227d2a3b4170797796425a59d1dd2ed5fd231db9b4244468ba327acd0b"),
}
LIBS = {"avcodec": 61, "avformat": 61, "avutil": 59}


def sources(cache, offline):
    cache.mkdir(parents=True, exist_ok=True)
    for name, (url, digest) in SOURCES.items():
        path = cache / name
        if not path.exists():
            if offline:
                raise RuntimeError(f"Missing cached replay source in offline build: {path}")
            print("Downloading", url, flush=True)
            with tempfile.TemporaryDirectory(dir=cache) as directory:
                download = Path(directory) / name
                with urllib.request.urlopen(url, timeout=120) as source, download.open("wb") as out:
                    shutil.copyfileobj(source, out)
                if hashlib.sha256(download.read_bytes()).hexdigest() != digest:
                    raise RuntimeError(f"Checksum mismatch for {url}")
                download.replace(path)
        elif hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise RuntimeError(f"Checksum mismatch for {path}")
        yield path


def build(work, target, jobs):
    # Use temporary install paths so spaces in the project path never enter
    # upstream makefiles or pkg-config files. Nothing installs system-wide.
    ffmpeg = work / "ffmpeg-7.1.6"
    deps = work / "deps"
    install = work / "install"
    windows = target == "windows"
    cross = "x86_64-w64-mingw32-" if windows else ""
    make = ["make", "-s", f"-j{jobs}"]
    env = dict(os.environ)
    env.pop("MAKEFLAGS", None)
    env["PKG_CONFIG_PATH"] = os.pathsep.join(filter(None, [str(deps / "lib/pkgconfig"), env.get("PKG_CONFIG_PATH")]))

    def run(cwd, args):
        print("Running", *args, flush=True)
        subprocess.run(args, cwd=cwd, env=env, check=True)

    run(work / "nv-codec-headers-n12.1.14.0", [*make, f"PREFIX={deps}", "install"])
    h264 = [*make, f"PREFIX={deps}", "ARCH=x86_64", "install-static"]
    config = ["./configure", f"--prefix={install}", "--disable-autodetect", "--disable-everything",
              "--disable-programs", "--disable-doc", "--disable-debug", "--disable-static", "--enable-shared",
              "--disable-network", "--disable-avdevice", "--disable-avfilter", "--disable-swscale",
              "--disable-swresample", "--enable-protocol=file", "--enable-muxer=mp4,mov",
              "--enable-decoder=h264", "--enable-libopenh264", "--enable-ffnvcodec", "--enable-nvenc",
              "--enable-encoder=libopenh264,h264_nvenc,qtrle"]
    if windows:
        h264.extend(["OS=mingw_nt", f"CC={cross}gcc", f"CXX={cross}g++", f"AR={cross}ar",
                     "STATIC_LDFLAGS=-l:libstdc++.a"])
        config.extend(["--arch=x86_64", "--target-os=mingw32", f"--cross-prefix={cross}",
                       "--pkg-config=pkg-config", "--extra-ldflags=-static-libgcc",
                       "--enable-mediafoundation", "--enable-encoder=h264_mf"])
    else:
        config.extend(["--enable-vaapi", "--enable-encoder=h264_vaapi", "--disable-xlib"])
    run(work / "openh264-2.6.0", h264)
    run(ffmpeg, config)
    enabled = (ffmpeg / "config_components.h").read_text()
    for component in ("H264_DECODER", "LIBOPENH264_ENCODER", "QTRLE_ENCODER", "H264_NVENC_ENCODER",
                      "H264_MF_ENCODER" if windows else "H264_VAAPI_ENCODER", "MP4_MUXER", "MOV_MUXER"):
        if f"#define CONFIG_{component} 1" not in enabled:
            raise RuntimeError("Missing FFmpeg component " + component)
    run(ffmpeg, [*make, "install-libs", "install-headers"])
    return install


def stage(work, install, target, output):
    licenses = output / "licenses"
    licenses.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(work / "ffmpeg-7.1.6/COPYING.LGPLv2.1", licenses / "FFmpeg-LGPL-2.1.txt")
    shutil.copyfile(work / "openh264-2.6.0/LICENSE", licenses / "OpenH264.txt")
    headers = work / "nv-codec-headers-n12.1.14.0/include/ffnvcodec"
    with (licenses / "nv-codec-headers.txt").open("w") as file:
        for path in sorted(headers.glob("*.h")):
            print(path.name, path.read_text().split("*/", 1)[0] + "*/", sep="\n", file=file)
    shutil.copytree(install / "include", output / "include", dirs_exist_ok=True)
    for library, major in LIBS.items():
        if target == "windows":
            name = f"{library}-{major}"
            (output / "bin").mkdir(exist_ok=True)
            shutil.copyfile(install / "bin" / (name + ".dll"), output / "bin" / (name + ".dll"))
            shutil.copyfile(work / f"ffmpeg-7.1.6/lib{library}/{name}.def", output / (name + ".def"))
        else:
            name = f"lib{library}.so.{major}"
            (output / "lib").mkdir(exist_ok=True)
            shutil.copyfile(install / "lib" / name, output / "lib" / name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=("linux", "windows"), default="linux")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path)
    parser.add_argument("--offline", action="store_true", help="Only use previously downloaded source archives")
    parser.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 2))
    parser.add_argument("--sources", type=Path, help="Also write a matching source distribution")
    args = parser.parse_args()
    archives = list(sources(args.cache or args.output.parent / "replay-downloads", args.offline))
    if args.sources:
        with zipfile.ZipFile(args.sources, "w") as bundle:
            for path in [*archives, Path(__file__)]:
                bundle.write(path, path.name)
            bundle.writestr("BUILD.txt", "Use a Linux x86-64 build host with GCC, G++, make, pkg-config, "
                            "nasm, libva-dev, Python 3 and, for Windows, g++-mingw-w64-x86-64-win32.\n"
                            "The sources are unmodified. Run the following in the extracted folder.\n"
                            "python3 build_replay_libraries.py --target linux --output linux --cache .\n"
                            "python3 build_replay_libraries.py --target windows --output windows --cache .\n")
    with tempfile.TemporaryDirectory(prefix="replay-build-") as directory:
        work = Path(directory)
        for path in archives:
            with tarfile.open(path) as archive:
                archive.extractall(work, filter="data")
        install = build(work, args.target, args.jobs)
        stage(work, install, args.target, args.output)


if __name__ == "__main__":
    main()
