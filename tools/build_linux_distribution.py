#!/usr/bin/env python3
"""Train Clang PGO on the prepared town and build the Linux ThinLTO distribution."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def build(directory: Path, llvm_suffix: str, jobs: int, profile: Path | None = None) -> None:
    training = profile is None
    subprocess.run([
        "cmake", "-S", ROOT, "-B", directory, "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_C_COMPILER=clang{llvm_suffix}", f"-DCMAKE_CXX_COMPILER=clang++{llvm_suffix}",
        "-DGD_VIEWER=ON", "-DGD_MULTIPLAYER=ON", "-DGD_THINLTO=ON",
        f"-DBUILD_TESTING={'ON' if training else 'OFF'}",
        f"-DGD_PGO_GENERATE={'ON' if training else 'OFF'}", f"-DGD_PGO_PROFILE={profile or ''}",
    ], check=True)
    targets = ("benchmark_windows", "benchmark_zombie_visibility") if training else ("godollo_server", "godollo_client")
    subprocess.run(["cmake", "--build", directory, "--parallel", str(jobs),
                    "--target", "godollo_viewer", *targets], check=True)


def train(training: Path, scene: Path, profdata: str, output: Path) -> None:
    # Keep saves and executable-relative viewer settings out of the user's game.
    with tempfile.TemporaryDirectory(prefix="training-", dir=output.parent) as temp:
        work = Path(temp)
        windows = training / "multiplayer/benchmark_windows"
        fixtures = work / "fixtures"
        subprocess.run([windows, "fixtures", scene, fixtures], cwd=ROOT, check=True,
                       env={**os.environ, "LLVM_PROFILE_FILE": str(work / "setup.profraw")})

        profiles = []

        def record(name, *command):
            raw = work / f"{name}.profraw"
            print(f"Training on {name}", flush=True)
            subprocess.run(command, cwd=ROOT, check=True, env={**os.environ, "LLVM_PROFILE_FILE": str(raw)})
            if not raw.is_file() or not raw.stat().st_size:
                raise RuntimeError(f"No profile recorded for {name}. Check GD_PGO_GENERATE and the LLVM runtime.")
            profiles.append(raw)

        for damaged in (False, True):
            name = "damaged" if damaged else "street"
            run = work / name
            run.mkdir()
            viewer = shutil.copy(training / "godollo_viewer", run)
            save = run / "windows.sav"
            if damaged:
                shutil.copyfile(fixtures / "5000.sav", save)
                route = ("--time-of-day", "13", "--no-birds", "--spawn", "-681", "-357",
                         "--benchmark-walk", "-50", "--zombie-count", "100000", "--zombie-radius", "1000")
            else:
                route = ("--time-of-day", "12", "--spawn", "-526.465", "296.095",
                         "--benchmark-walk", "-90", "--zombie-count", "100", "--zombie-radius", "150")
            record(name, viewer, scene, "--hidden", "--fixed-step", "--frames", "240" if damaged else "600",
                   "--windowed", "--resolution", "1280x720", "--day-length", "0", "--no-audio",
                   "--doodad-save", run / "doodads.json", "--window-save", save, *route)

        record("server", windows, "server", scene, fixtures / "500.sav", "100000", work / "server.csv")
        record("visibility", training / "benchmark_zombie_visibility", work / "visibility.csv")
        # Merge exactly these four runs. Exclude fixture setup and any older profiles.
        merged = work / "game.profdata"
        subprocess.run([profdata, "merge", "-o", merged, *profiles], check=True)
        merged.replace(output)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build-distribution")
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--llvm-version", type=int, help="Use versioned LLVM tools, e.g. clang++-19")
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("--protobuf-license", type=Path, default=Path("/usr/share/doc/libprotobuf-dev/copyright"))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    if not args.map.is_file():
        parser.error(f"Missing prepared Gödöllő map {args.map}")
    if not args.protobuf_license.is_file():
        parser.error("Install libprotobuf-dev or supply --protobuf-license for the packaged client")
    suffix = f"-{args.llvm_version}" if args.llvm_version else ""
    profdata = f"llvm-profdata{suffix}"
    if not shutil.which(profdata):
        parser.error(f"Missing {profdata}. Use --llvm-version to select a matching LLVM installation.")

    base = args.build_dir.resolve()
    training = base / "training"
    release = base / "release"
    profile = base / "game.profdata"
    build(training, suffix, args.jobs)
    train(training, args.map.resolve(), profdata, profile)
    build(release, suffix, args.jobs, profile)
    subprocess.run(["cmake", f"-DBUILD_DIR={release}", f"-DPROTOBUF_LICENSE={args.protobuf_license.resolve()}",
                    "-P", ROOT / "multiplayer/linux/package.cmake"], check=True)


if __name__ == "__main__":
    main()
