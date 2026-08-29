# PlatformIO post-build script: merge bootloader + partitions + app into one .bin
# Usage: pio run -t merge -e supermini

Import("env")

import os
from os.path import join


def merge_firmware(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    progname = env.subst("${PROGNAME}")
    framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    esptool = join(env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py")
    boot_app0 = join(framework_dir, "tools", "partitions", "boot_app0.bin")
    merged = join(build_dir, "firmware-merged.bin")
    mcu = env.BoardConfig().get("build.mcu", "esp32c3")
    flash_size = env.BoardConfig().get("upload.flash_size", "4MB")

    inputs = [
        ("0x0", join(build_dir, "bootloader.bin")),
        ("0x8000", join(build_dir, "partitions.bin")),
        ("0xe000", boot_app0),
        ("0x10000", join(build_dir, f"{progname}.bin")),
    ]
    for _, path in inputs:
        if not os.path.isfile(path):
            raise FileNotFoundError(f"Missing build artifact: {path}")

    cmd = [
        env.subst("$PYTHONEXE"), esptool, "--chip", mcu, "merge_bin",
        "-o", merged, "--flash_mode", "keep", "--flash_freq", "80m",
        "--flash_size", flash_size,
    ]
    for offset, path in inputs:
        cmd.extend([offset, path])
    env.Execute(" ".join(f'"{item}"' if " " in item else item for item in cmd))


env.AddCustomTarget(
    name="merge",
    dependencies="${BUILD_DIR}/${PROGNAME}.bin",
    actions=env.Action(merge_firmware, "Merging complete Sentinel image"),
    title="Merge firmware",
    description="Create firmware-merged.bin for one-step flashing",
)
