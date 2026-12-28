# Copyright 2021 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

"""Exercise an installed Dawn SDK from a separate C project."""

from pathlib import Path
import time


def run_suite(runner):
    build = Path(runner.build_dir).resolve()
    if not (build / "CMakeCache.txt").is_file():
        return runner._create_infra_error("missing_build", str(build))
    cache = {}
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        if not line or line.startswith(("#", "//")) or "=" not in line:
            continue
        name, value = line.split("=", 1)
        cache[name.split(":", 1)[0]] = value

    simulator = "simulator" in cache.get("CMAKE_OSX_SYSROOT", "").lower()
    if runner.args.dawn_simulator and not simulator:
        return runner._create_infra_error("wrong_platform", "Configure an iOS simulator build")
    install = build / "dawn-install"
    consumer = build / "dawn-consumer"
    config = cache.get("CMAKE_BUILD_TYPE") or "Release"
    code, out, err = runner.run_command([
        "cmake", "--install", str(build), "--config", config, "--prefix", str(install)])
    if code:
        return runner._create_infra_error("install_failed", out + err)
    packages = list(install.glob("**/skityConfig.cmake"))
    if len(packages) != 1:
        return runner._create_infra_error("missing_package", str(packages))

    # Forward the target toolchain and SDK inputs, without inheriting any
    # Skity source-tree headers or build-tree library search paths.
    args = ["cmake", "-S", str(Path(runner.repo_root) / "test" / "dawn_sdk"),
            "-B", str(consumer), "-G", cache["CMAKE_GENERATOR"],
            f"-Dskity_DIR={packages[0].parent}", f"-DCMAKE_BUILD_TYPE={config}"]
    bundled = (install / "include" / "webgpu" / "webgpu.h").is_file()
    keys = ["CMAKE_TOOLCHAIN_FILE", "CMAKE_SYSTEM_NAME", "CMAKE_OSX_SYSROOT",
            "CMAKE_OSX_DEPLOYMENT_TARGET", "CMAKE_OSX_ARCHITECTURES",
            "ANDROID_ABI", "ANDROID_PLATFORM", "ANDROID_STL"]
    if bundled:
        args.extend(["-UDawn_DIR", "-USKITY_DAWN_FETCH", "-UFETCHCONTENT_SOURCE_DIR_SKITY_DAWN_*"])
    else:
        keys.extend(["Dawn_DIR", "SKITY_DAWN_FETCH", "FETCHCONTENT_SOURCE_DIR_SKITY_DAWN_SDK",
                     "FETCHCONTENT_SOURCE_DIR_SKITY_DAWN_HEADERS"])
    for key in keys:
        if cache.get(key):
            args.append(f"-D{key}={cache[key]}")
    if not bundled and cache.get("SKITY_DAWN_FETCH") == "ON":
        for name in ("sdk", "headers"):
            source = build / "_deps" / f"skity_dawn_{name}-src"
            if source.is_dir():
                args.append(f"-DFETCHCONTENT_SOURCE_DIR_SKITY_DAWN_{name.upper()}={source}")
    for stage, command in (
        ("consumer_configure", args),
        ("consumer_link", ["cmake", "--build", str(consumer), "--config", config]),
    ):
        code, out, err = runner.run_command(command)
        if code:
            return runner._create_infra_error(stage, out + err)

    manifest = consumer / f"consumer-{config}.txt"
    if not manifest.is_file():
        return runner._create_infra_error("consumer_missing", str(manifest))
    binary, kind = manifest.read_text().splitlines()
    if not Path(binary).is_file():
        return runner._create_infra_error("consumer_missing", binary)
    validation = "cross_link"
    if kind == "EXECUTABLE" and (not simulator or runner.args.dawn_simulator):
        command = [binary]
        validation = "native_run"
        if simulator:
            command = ["xcrun", "simctl", "spawn", runner.args.dawn_simulator, binary]
            validation = "simulator_run"
        code, out, err = runner.run_command(command)
        if code:
            return runner._create_infra_error("consumer_run", f"Exit {code}\n{out}{err}")
    return {
        "summary": {"total": 1, "passed": 1, "failed": 0,
                    "duration_ms": int((time.time() - runner.started) * 1000)},
        "failures": [], "install": str(install),
        "validation": validation, "consumer_bytes": Path(binary).stat().st_size,
        "installed_bytes": {p.name: p.stat().st_size for p in install.glob("lib*/libskity*")
                            if p.is_file() and not p.is_symlink()},
    }
