#!/usr/bin/env python3
# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import re
import shutil
import subprocess
from tarfile import TarInfo, open as open_tar
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[1] / "engine"
SHADERS = ROOT / "shaders"
PASSES = SHADERS / "passes.txt"
LICENCE = "// Copyright 2026 59xa\n// SPDX-License-Identifier: Apache-2.0\n\n"


def source_digest(passes):
    files = {PASSES, *(SHADERS / "common").glob("*.hlsli"),
             ROOT / "include/vibranceUI/graphics/liquid_glass.hlsli"}
    files.update(SHADERS / shader[1] for shader in passes)
    digests = b"".join(sha256(path.read_text(encoding="utf-8").encode("utf-8")).hexdigest().encode() + b"\n"
                       for path in sorted(files, key=lambda path: path.relative_to(ROOT).as_posix()))
    return sha256(digests).hexdigest().encode() + b"\n"


def generate(target, shader, directory, dxc, cross, validator):
    name, source, profile, _targets, defines = shader
    stem, stage = name.rsplit(".", 1)
    define_flags = ["-D" + define for define in defines.split(",") if define]
    command = [dxc, "-HV", "2021", "-E", "main", "-T", profile,
               "-I", str(SHADERS), "-I", str(ROOT / "include"), "-spirv"]
    if target == "metal":
        entry = f"{stem}_{stage}"
        binary = directory / f"{entry}.spv"
        subprocess.run([*command, "-fcgl", "-fspv-target-env=vulkan1.2", "-DVIBRANCE_METAL=1",
                        *define_flags, "-Fo", str(binary), str(SHADERS / source)], check=True)
        if validator:
            subprocess.run([validator, "--target-env", "vulkan1.2", str(binary)], check=True)
        result = subprocess.run([cross, str(binary), "--msl", "--msl-version", "30000", "--msl-decoration-binding",
                                 "--rename-entry-point", "main", entry, stage], check=True, capture_output=True, text=True)
        msl = re.sub(r"\bprimitive_type\b", "vibrance_primitive_type", result.stdout)
        return {f"metal/{entry}.metal": (LICENCE + msl.rstrip() + "\n").encode()}

    binaries = {}
    for version, suffix in (("1.2", "_vulkan12"), ("1.3", "")):
        binary = directory / f"{stem}{suffix}.{stage}.spv"
        subprocess.run([*command, "-O3", f"-fspv-target-env=vulkan{version}", "-DVIBRANCE_VULKAN_SAMPLE_LOOPS=1",
                        *define_flags, "-Fo", str(binary), str(SHADERS / source)], check=True)
        if validator:
            subprocess.run([validator, "--target-env", f"vulkan{version}", str(binary)], check=True)
        binaries[binary.name] = binary.read_bytes()
    return binaries


def archive(files):
    output = BytesIO()
    with open_tar(fileobj=output, mode="w:xz") as bundled:
        for name, contents in sorted(files.items()):
            info = TarInfo(name)
            info.size = len(contents)
            bundled.addfile(info, BytesIO(contents))
    return output.getvalue()


def main():
    parser = argparse.ArgumentParser(description="Generate the bundled Vulkan shaders and Metal sources from HLSL.")
    parser.add_argument("--target", choices=["all", "vulkan", "metal"], default="all")
    parser.add_argument("--dxc", default="dxc")
    parser.add_argument("--spirv-cross", default="spirv-cross")
    parser.add_argument("--validator", default=shutil.which("spirv-val"))
    parser.add_argument("--output", type=Path, default=SHADERS / "generated")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    passes = [line.split("|") for line in PASSES.read_text(encoding="utf-8").splitlines() if line]
    targets = ("vulkan", "metal") if args.target == "all" else (args.target,)
    output = {}
    with TemporaryDirectory() as temporary, ThreadPoolExecutor(max_workers=4) as workers:
        for target in targets:
            stages = [shader for shader in passes if target in shader[3].split(",")]
            files = {}
            tasks = [workers.submit(generate, target, shader, Path(temporary), args.dxc,
                                    args.spirv_cross, args.validator) for shader in stages]
            for task in tasks:
                files.update(task.result())
            output[f"{target}.sha256"] = source_digest(stages)
            if target == "vulkan":
                output["vulkan.tar.xz"] = archive(files)
            else:
                output.update(files)
    different = []
    for name, contents in output.items():
        path = args.output / name
        if args.check:
            existing = (path.read_bytes() if name.endswith(".tar.xz") else
                        path.read_text(encoding="utf-8").encode("utf-8")) if path.exists() else b""
            if existing != contents:
                different.append(name)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(contents)
    if different:
        parser.exit(1, "Out-of-date shader assets: " + ", ".join(different) + "\n")


if __name__ == "__main__":
    main()
