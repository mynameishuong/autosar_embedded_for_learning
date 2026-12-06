"""Build and exercise the native ECU host simulation with Python 3."""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "host"
DEMO = ROOT / "scenarios" / "demo.trace"
EXPECTED = ROOT / "scenarios" / "demo.expected"


def find_compiler(requested: str | None) -> list[str]:
    if requested:
        executable = shutil.which(requested)
        if executable is None:
            raise RuntimeError(f"Compiler not found: {requested}")
        return [executable, "cc"] if Path(executable).stem.lower() == "zig" else [executable]

    for candidate in ("cc", "gcc", "clang", "cl", "zig"):
        found = shutil.which(candidate)
        if found:
            return [found, "cc"] if candidate == "zig" else [found]

    if importlib.util.find_spec("ziglang") is not None:
        return [sys.executable, "-m", "ziglang", "cc"]
    raise RuntimeError("Install a C11 compiler or use --cc with an existing compiler.")


def build_program(compiler: list[str], entry_point: str, name: str, host_drivers: bool = False,
                  trace_calls: bool = False) -> Path:
    BUILD.mkdir(parents=True, exist_ok=True)
    output = BUILD / (name + (".exe" if os.name == "nt" else ""))
    modules = sorted((ROOT / "src").glob("*.c"))
    if host_drivers:
        modules.extend(sorted((ROOT / "src" / "host").glob("*.c")))
    if trace_calls:
        modules.append(ROOT / "sim" / "lab_trace.c")
    sources = [str(ROOT / entry_point), *(str(path) for path in modules)]
    include = str(ROOT / "include")
    env = os.environ.copy()
    if compiler[-1] == "cc":
        zig_cache = Path(tempfile.gettempdir()) / "autosar-cabin-fan-zig-cache"
        env.setdefault("ZIG_GLOBAL_CACHE_DIR", str(zig_cache))
        env.setdefault("ZIG_LOCAL_CACHE_DIR", str(BUILD / ".zig-local-cache"))

    if Path(compiler[0]).stem.lower() in ("cl", "clang-cl"):
        flags = ["/nologo", "/std:c11", "/W4", "/WX", "/D_CRT_SECURE_NO_WARNINGS",
                 f"/I{include}", f"/Fe{output}"]
        libraries = ["bcrypt.lib"] if host_drivers else []
        if trace_calls:
            flags.append("/DAUTOSAR_LAB_TRACE")
    else:
        flags = ["-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
                 "-I", include, "-o", str(output)]
        libraries = ["-lbcrypt"] if host_drivers else []
        if trace_calls:
            flags.append("-DAUTOSAR_LAB_TRACE")
    subprocess.run([*compiler, *flags, *sources, *libraries], cwd=BUILD, env=env, check=True)
    return output


def check_demo(simulator: Path) -> None:
    with DEMO.open("rb") as trace:
        output = subprocess.run(
            [str(simulator)], stdin=trace, check=True, capture_output=True, text=True
        ).stdout
    expected = EXPECTED.read_text(encoding="ascii")
    if output != expected:
        raise RuntimeError(f"Demo output differs.\nExpected:\n{expected}\nActual:\n{output}")
    print("PASS demo trace", flush=True)


def check_boot(simulator: Path) -> None:
    outcomes = {
        "trial": ("B", "selected", 13),
        "fallback": ("A", "fallback", 13),
        "rollback": ("A", "rollback", 17),
        "maintenance": ("-", "maintenance", 4),
        "recovery": ("-", "recovery", 4),
    }
    for scenario, (slot, reason, count) in outcomes.items():
        output = subprocess.run([str(simulator), scenario], check=True, capture_output=True, text=True).stdout
        events = {item["stage"]: item for item in map(json.loads, output.splitlines())}
        decision = events.get("select", {})
        if len(events) != count or (decision.get("slot"), decision.get("reason")) != (slot, reason):
            raise RuntimeError(f"Boot {scenario}: unexpected path or slot: {decision}")
        if slot == "-":
            stayed = events["recovery"]
            if stayed["osStarted"] or stayed["vtor"] != 0 or stayed["tasks"]:
                raise RuntimeError(f"Boot {scenario}: application started: {stayed}")
            continue
        if events["boot_crt"]["bootRam"] != [0xB001, 0, 1] or events["app_crt"]["appRam"] != [0xCAFE, 0, 1]:
            raise RuntimeError(f"Boot {scenario}: unexpected CRT initialization")
        handoff = events["handoff"]
        base = 0x08042000 if slot == "B" else 0x08012000
        if (handoff["vtor"], handoff["msp"], handoff["resetVector"]) != (base, 0x20020000, base + 9):
            raise RuntimeError(f"Boot {scenario}: unexpected handoff: {handoff}")
        if events["rx20"]["tasks"][1]["state"] != 3 or events["rx20"]["tasks"][1]["runs"] != 2:
            raise RuntimeError(f"Boot {scenario}: RxTask did not wake and return to WAITING")
        cycle = events["cycle100"]
        if cycle["lastTx"] != {"id": "322", "data": "1901"} or events["diag320"]["lastTx"] != {
            "id": "7E8", "data": "0562F20101010000",
        }:
            raise RuntimeError(f"Boot {scenario}: unexpected COM or UDS output")
        if scenario == "trial" and (handoff["attemptsB"] != 1 or handoff["confirmedB"] or
                                     not cycle["confirmedB"] or cycle["attemptsB"] != 0):
            raise RuntimeError("Boot trial: confirmation did not follow the first healthy COM cycle")
        if scenario == "rollback" and (events["watchdog1"]["attemptsB"], events["watchdog2"]["attemptsB"],
                                        cycle["confirmedB"]) != (1, 2, False):
            raise RuntimeError("Boot rollback: unconfirmed attempts were not retained across resets")
    print("PASS bootloader, OSEK scheduling and application traces (5 scenarios)", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("CC"), help="C compiler executable")
    subparsers = parser.add_subparsers(dest="command", required=True)
    subparsers.add_parser("build", help="compile the simulator")
    subparsers.add_parser("demo", help="run the included trace")
    subparsers.add_parser("test", help="verify ECU, driver and boot behavior, traces, and ARXML references")
    drivers = subparsers.add_parser("drivers", help="run the Windows wireless, crypto and flash demo")
    drivers.add_argument("input", nargs="*", help="optional temperature in C and enable flag")
    boot = subparsers.add_parser("boot", help="run the Windows bootloader and OSEK-style simulation")
    boot.add_argument("scenario", choices=("trial", "fallback", "rollback", "maintenance", "recovery"),
                      default="trial", nargs="?")
    run = subparsers.add_parser("run", help="replay a trace file or use - for stdin")
    run.add_argument("trace")
    lab = subparsers.add_parser("serve", help="serve the interactive lab on a local HTTP port")
    lab.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()

    try:
        compiler = find_compiler(args.cc)
        if args.command == "serve":
            from lab import serve

            simulator = build_program(compiler, "sim/main.c", "autosar_lab_sim", trace_calls=True)
            driver = (
                build_program(compiler, "sim/driver_demo.c", "autosar_lab_drivers",
                              host_drivers=True, trace_calls=True)
                if os.name == "nt" else None
            )
            boot_demo = (
                build_program(compiler, "sim/boot_demo.c", "autosar_lab_boot",
                              host_drivers=True, trace_calls=True)
                if os.name == "nt" else None
            )
            command = [sys.executable, "-X", "utf8", str(Path(__file__).resolve())]
            if args.cc:
                command.extend(["--cc", args.cc])
            serve(args.port, simulator, driver, boot_demo, [*command, "test"])
            return 0
        if args.command == "boot":
            if os.name != "nt":
                raise RuntimeError("The boot demo uses Windows CNG.")
            boot_demo = build_program(compiler, "sim/boot_demo.c", "boot_demo", host_drivers=True)
            return subprocess.run([str(boot_demo), args.scenario], check=False).returncode
        if args.command == "drivers":
            if os.name != "nt":
                raise RuntimeError("The driver demo uses Windows CNG.")
            driver_demo = build_program(compiler, "sim/driver_demo.c", "driver_demo", host_drivers=True)
            return subprocess.run([str(driver_demo), *args.input], check=False).returncode
        simulator = build_program(compiler, "sim/main.c", "autosar_sim")
        if args.command == "build":
            print(simulator)
        elif args.command == "test":
            tests = build_program(compiler, "tests/test_ecu.c", "test_ecu")
            subprocess.run([str(tests)], check=True)
            check_demo(simulator)
            subprocess.run([sys.executable, str(ROOT / "tools" / "check_arxml.py")], check=True)
            if os.name == "nt":
                tests = build_program(compiler, "tests/test_drivers.c", "test_drivers", host_drivers=True)
                subprocess.run([str(tests)], check=True)
                driver_demo = build_program(compiler, "sim/driver_demo.c", "driver_demo", host_drivers=True)
                expected = (ROOT / "scenarios" / "drivers.expected").read_text(encoding="ascii")
                actual = subprocess.run([str(driver_demo)], check=True, capture_output=True, text=True).stdout
                if actual != expected:
                    raise RuntimeError(f"Driver trace differs.\nExpected:\n{expected}\nActual:\n{actual}")
                print("PASS wireless/crypto/flash driver trace", flush=True)
                boot_demo = build_program(compiler, "sim/boot_demo.c", "boot_demo", host_drivers=True)
                check_boot(boot_demo)
        else:
            trace = DEMO if args.command == "demo" else args.trace
            if trace == "-":
                return subprocess.run([str(simulator)], check=False).returncode
            with Path(trace).open("rb") as source:
                return subprocess.run([str(simulator)], stdin=source, check=False).returncode
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
