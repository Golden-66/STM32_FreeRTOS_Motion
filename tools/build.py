"""Build the Cortex-M4F firmware or run the native C++ parity test."""
import argparse
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE = ROOT / "firmware"
SRC = ROOT / "src"


def run(*command):
    subprocess.run([str(arg) for arg in command], check=True)


def host(zig):
    target = ROOT / "build" / ("motion-test.exe" if sys.platform == "win32" else "motion-test")
    target.parent.mkdir(exist_ok=True)
    run(zig, "c++", "-O2", "-Wall", "-Wextra", "-Werror", "-std=c++17", f"-I{SRC}",
        ROOT / "tests/host.cpp", SRC / "motion.cpp", "-o", target)
    run(target, ROOT / "build/parity.txt")


def firmware(zig, kernel, capture):
    kernel = kernel.resolve()
    version = (kernel / "include/task.h").read_text(encoding="utf-8")
    if not re.search(r'tskKERNEL_VERSION_NUMBER\s+"V11\.1\.0"', version):
        raise ValueError("Build requires FreeRTOS-Kernel V11.1.0")
    output = ROOT / "build" / ("capture" if capture else "firmware")
    output.mkdir(parents=True, exist_ok=True)
    port = kernel / "portable/GCC/ARM_CM4F"
    machine = ["-target", "thumb-freestanding-eabihf", "-mcpu=cortex_m4+vfp4d16sp",
               "-mthumb", "-mfpu=fpv4-sp-d16"]
    flags = ["-ffreestanding", "-fno-builtin", "-ffunction-sections", "-fdata-sections", "-Os",
             f"-I{SRC}", f"-I{FIRMWARE}", f"-I{FIRMWARE / 'freestanding'}", f"-I{kernel / 'include'}",
             f"-I{port}", "-ffile-prefix-map=" + str(ROOT) + "=."]
    if capture:
        flags += ["-DMOTION_CAPTURE=1"]
    units = {
        "cc": [FIRMWARE / "startup.S", FIRMWARE / "mem.c", kernel / "tasks.c", kernel / "queue.c",
               kernel / "list.c", kernel / "portable/MemMang/heap_4.c", port / "port.c"],
        "c++": [SRC / "motion.cpp", FIRMWARE / "board.cpp", FIRMWARE / "app.cpp"],
    }
    objects = []
    for compiler, sources in units.items():
        cpp = ["-std=c++17", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror"] if compiler == "c++" else []
        for source in sources:
            obj = output / (source.stem + ".o")
            run(zig, compiler, *machine, *flags, *cpp, "-c", source, "-o", obj)
            objects.append(obj)
    elf = output / "motion.elf"
    binary = output / "motion.bin"
    run(zig, "cc", *machine, "-nostdlib", f"-Wl,-T,{FIRMWARE / 'flash.ld'}", "-Wl,-e,Reset_Handler", "-Wl,--gc-sections",
        *objects, "-o", elf)
    run(sys.executable, ROOT / "tools/pack_bin.py", elf, binary)
    run(sys.executable, ROOT / "tools/verify_elf.py", elf, binary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", default="zig")
    parser.add_argument("--kernel", type=Path)
    parser.add_argument("--host", action="store_true")
    parser.add_argument("--capture", action="store_true")
    args = parser.parse_args()
    if not args.host and not args.kernel:
        parser.error("Specify --host or supply --kernel /path/to/FreeRTOS-Kernel")
    if args.host:
        host(args.zig)
    if args.kernel:
        firmware(args.zig, args.kernel, args.capture)


if __name__ == "__main__":
    main()
