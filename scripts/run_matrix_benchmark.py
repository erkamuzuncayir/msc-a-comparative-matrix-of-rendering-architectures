#!/usr/bin/env python3
import os
import sys
import time
import shutil
import subprocess
import csv
import re
import argparse
from datetime import datetime
from typing import Dict, Any, Optional

WORKSPACE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

DEFAULT_COMPILER = "gcc"
DEFAULT_BUILD_TYPE = "release"

# Windows builds produce an .exe; Linux builds produce a bare executable
BINARY_NAME = "DissertationProject.exe" if os.name == "nt" else "DissertationProject"

# Compiler profiles: folder base name, required tool executables, target platform
COMPILER_PROFILES = {
    "gcc":           {"base": "GCC",           "tools": ["gcc", "g++"],           "platform": "Linux"},
    "clang":         {"base": "Clang",         "tools": ["clang", "clang++"],     "platform": "Linux"},
    "clang-windows": {"base": "Clang-Windows", "tools": ["clang-cl", "lld-link"], "platform": "Windows"},
    "msvc":          {"base": "MSVC",          "tools": ["cl"],                   "platform": "Windows"},
}

# (compiler, build type) -> CMake preset folder prefix.
# Note: this project's CMakePresets.json defines Release presets only for the
# Windows toolchains (clang-windows, msvc); no Debug variants exist for them.
BUILD_PREFIX_MAP = {
    ("gcc", "release"):           "Release-GCC-Linux",
    ("gcc", "debug"):             "Debug-GCC-Linux",
    ("clang", "release"):         "Release-Clang-Linux",
    ("clang", "debug"):           "Debug-Clang-Linux",
    ("clang-windows", "release"): "Release-Clang-Windows",
    ("msvc", "release"):          "Release-MSVC",
}

# Reverse lookup: build folder prefix -> (compiler, build type) for hint messages
PREFIX_TO_COMBO = {v: (c, b) for (c, b), v in BUILD_PREFIX_MAP.items()}

def current_platform() -> str:
    return "Windows" if os.name == "nt" else "Linux"

def resolve_build_prefix(compiler: str, build_type: str) -> str:
    """Map (compiler, build type) to a CMake preset folder prefix, with platform guardrails."""
    profile = COMPILER_PROFILES[compiler]
    platform = current_platform()

    if profile["platform"] != platform:
        print(f"[-] Wrong platform: compiler '{compiler}' targets {profile['platform']}, "
              f"but this machine is {platform}. "
              f"Linux toolchains: gcc, clang. Windows toolchains: clang-windows, msvc.")
        sys.exit(1)

    key = (compiler, build_type)
    if key not in BUILD_PREFIX_MAP:
        print(f"[-] Invalid combination: --compiler {compiler} + --build-type {build_type}. "
              f"Valid combinations: {', '.join(f'{c}+{b}' for c, b in BUILD_PREFIX_MAP)}.")
        sys.exit(1)

    return BUILD_PREFIX_MAP[key]

def missing_compiler_tools(compiler: str) -> list:
    """Return compiler tool executables that are not installed / not on PATH."""
    return [t for t in COMPILER_PROFILES[compiler]["tools"] if shutil.which(t) is None]

def build_executable_map(build_prefix: str) -> Dict[tuple, tuple]:
    """Construct the executable map for a given build folder prefix.

    The CMake presets name their build folders as
    <prefix>-<CPU Arch>-<GPU Family>, e.g. Release-GCC-Linux-OOP-Traditional.
    """
    def exe(cpu_arch: str, gpu_family: str) -> str:
        return f"build/{build_prefix}-{cpu_arch}-{gpu_family}/{BINARY_NAME}"

    oop_trad = exe("OOP", "Traditional")
    dop_trad = exe("DOP", "Traditional")
    return {
        ("OOP", "Traditional - UBO"): (oop_trad, ["--render-mode", "ubo"]),
        ("OOP", "Traditional - Push Constants"): (oop_trad, ["--render-mode", "push"]),
        ("OOP", "Traditional - Instanced"): (oop_trad, ["--render-mode", "instanced"]),
        ("OOP", "Bindless"): (exe("OOP", "Bindless"), []),
        ("DOP", "Traditional - UBO"): (dop_trad, ["--render-mode", "ubo"]),
        ("DOP", "Traditional - Push Constants"): (dop_trad, ["--render-mode", "push"]),
        ("DOP", "Traditional - Instanced"): (dop_trad, ["--render-mode", "instanced"]),
        ("DOP", "Bindless"): (exe("DOP", "Bindless"), []),
    }

def list_available_binaries() -> list:
    """List build folders under build/ that contain a DissertationProject binary."""
    build_dir = os.path.join(WORKSPACE_DIR, "build")
    found = []
    if os.path.isdir(build_dir):
        for entry in sorted(os.listdir(build_dir)):
            candidate = os.path.join(build_dir, entry, BINARY_NAME)
            if os.path.isfile(candidate):
                found.append(entry)
    return found

def build_preset(preset_name: str, jobs: int) -> bool:
    """Configure and build a CMake preset. Returns True on success."""
    print(f"\n[*] Configuring preset: {preset_name}")
    try:
        res = subprocess.run(["cmake", "--preset", preset_name], cwd=WORKSPACE_DIR)
        if res.returncode != 0:
            print(f"[-] cmake configure failed for preset: {preset_name}")
            return False
        print(f"[*] Building preset: {preset_name} (parallel jobs: {jobs})")
        res = subprocess.run(["cmake", "--build", f"build/{preset_name}", "-j", str(jobs)], cwd=WORKSPACE_DIR)
        if res.returncode != 0:
            print(f"[-] cmake build failed for preset: {preset_name}")
            return False
        print(f"[✓] Preset built successfully: {preset_name}")
        return True
    except FileNotFoundError:
        print("[-] cmake not found on PATH — install CMake to use --auto-build")
        return False
    except Exception as e:
        print(f"[-] Build error for preset {preset_name}: {e}")
        return False

def suggest_build_prefixes() -> list:
    """Derive candidate build folder prefixes from folders present in build/."""
    prefixes = set()
    for entry in list_available_binaries():
        # Folder layout: <prefix>-<CPU Arch>-<GPU Family>, e.g. Release-Clang-Linux-DOP-Bindless
        for cpu in ("OOP", "DOP"):
            marker = f"-{cpu}-"
            idx = entry.find(marker)
            if idx > 0:
                prefixes.add(entry[:idx])
    return sorted(prefixes)

PRESET_CLI_MAP = {
    "CPU Stress": "cpu_stress",
    "Mixed AAA": "mixed_aaa",
    "GPU-Bound": "gpu_bound",
    "Dynamic": "dynamic",
    "cpu_stress": "cpu_stress",
    "mixed_aaa": "mixed_aaa",
    "gpu_bound": "gpu_bound",
    "dynamic": "dynamic",
}

PRESET_DISPLAY_MAP = {
    "CPU Stress": "CPU Stress",
    "Mixed AAA": "Mixed AAA",
    "GPU-Bound": "GPU-Bound",
    "Dynamic": "Dynamic",
    "cpu_stress": "CPU Stress",
    "mixed_aaa": "Mixed AAA",
    "gpu_bound": "GPU-Bound",
    "dynamic": "Dynamic",
}

def format_entity_str(count: int) -> str:
    if count >= 1_000_000:
        return f"{count // 1_000_000}M"
    if count >= 1_000:
        return f"{count // 1_000}k"
    return str(count)

def parse_benchmark_output(output: str) -> Dict[str, Any]:
    metrics: Dict[str, Any] = {}

    # Framerate (FPS): Avg: 1.96201 | 1% Low: 1.93276 | 0.1% Low: 1.93276 | Min: 0.0213925 | Max: 1.98704
    fps_match = re.search(r"Framerate \(FPS\)\s*:\s*Avg:\s*([\d\.]+)\s*\|\s*1%\s*Low:\s*([\d\.]+)\s*\|\s*0\.1%\s*Low:\s*([\d\.]+)", output)
    if fps_match:
        metrics["avg_fps"] = f"{float(fps_match.group(1)):.2f}"
        metrics["low1_fps"] = f"{float(fps_match.group(2)):.2f}"
        metrics["low01_fps"] = f"{float(fps_match.group(3)):.2f}"

    # Frame Time (ms): Avg: 509.741 | Min: 503.261 | Max: 517.394 | StdDev: 5.57072
    ft_match = re.search(r"Frame Time \(ms\)\s*:\s*Avg:\s*([\d\.]+)\s*\|\s*Min:\s*([\d\.]+)\s*\|\s*Max:\s*([\d\.]+)\s*\|\s*StdDev:\s*([\d\.]+)", output)
    if ft_match:
        metrics["avg_ft"] = f"{float(ft_match.group(1)):.3f}"
        metrics["min_ft"] = f"{float(ft_match.group(2)):.3f}"
        metrics["max_ft"] = f"{float(ft_match.group(3)):.3f}"
        metrics["std_ft"] = f"{float(ft_match.group(4)):.3f}"

    # CPU Active (ms): Avg: 12.3645
    cpu_active_match = re.search(r"CPU Active \(ms\)\s*:\s*Avg:\s*([\d\.]+)", output)
    if cpu_active_match:
        metrics["cpu_active"] = f"{float(cpu_active_match.group(1)):.3f}"

    # CPU Wait/Sync (ms): Avg: 496.319
    cpu_wait_match = re.search(r"CPU Wait/Sync \(ms\)\s*:\s*Avg:\s*([\d\.]+)", output)
    if cpu_wait_match:
        metrics["cpu_wait"] = f"{float(cpu_wait_match.group(1)):.3f}"

    # GPU Render (ms): Avg: 508.914
    gpu_match = re.search(r"GPU Render \(ms\)\s*:\s*Avg:\s*([\d\.]+)", output)
    if gpu_match:
        metrics["gpu_time"] = f"{float(gpu_match.group(1)):.3f}"

    # Draw Calls: Avg: 1275
    draw_calls_match = re.search(r"Draw Calls\s*:\s*Avg:\s*([\d\.]+)", output)
    if draw_calls_match:
        metrics["draw_calls"] = str(int(float(draw_calls_match.group(1))))

    # Scoped CPU Profiler Breakdown
    scoped_matches = re.findall(r"(?:\[\s*\d+\]|-)\s*([^:]+):\s*([\d\.\-eE]+)\s*ms", output)
    scopes = []
    for desc, val in scoped_matches:
        try:
            val_f = float(val)
            scopes.append((desc.strip(), val_f))
        except ValueError:
            pass
    # Ensure scopes are sorted descending by duration so Top 5 represents the true heaviest scopes
    scopes.sort(key=lambda x: x[1], reverse=True)
    metrics["scopes"] = [(desc, f"{val_f:.4f}") for desc, val_f in scopes]

    return metrics

def run_single_benchmark(cpu_arch: str, gpu_arch: str, preset: str, entity_count: int, duration: float, warmup: float, timeout_sec: Optional[float], no_ui: bool, frametimes_csv_path: Optional[str] = None, console_log_path: Optional[str] = None, executable_map: Optional[Dict[tuple, tuple]] = None, compiler: Optional[str] = None) -> Optional[Dict[str, Any]]:
    key = (cpu_arch, gpu_arch)
    if executable_map is None:
        executable_map = build_executable_map(BUILD_PREFIX_MAP[(DEFAULT_COMPILER, DEFAULT_BUILD_TYPE)])
    if key not in executable_map:
        print(f"[-] Invalid configuration key: {key}")
        return None

    binary_rel, extra_args = executable_map[key]
    binary_path = os.path.join(WORKSPACE_DIR, binary_rel)

    if not os.path.exists(binary_path):
        print(f"[-] Executable binary not found: {binary_path}")
        if compiler:
            missing_tools = missing_compiler_tools(compiler)
            if missing_tools:
                if compiler == "msvc":
                    print(f"[*] Warning: cl.exe not found on PATH — MSVC builds require the Visual Studio "
                          f"toolset (run from a Developer Command Prompt)")
                else:
                    print(f"[-] Compiler tool(s) not installed or not on PATH: {', '.join(missing_tools)}")
        available = list_available_binaries()
        if available:
            print(f"[*] Binaries found in build/: {', '.join(available)}")
            suggestions = suggest_build_prefixes()
            if suggestions:
                named = []
                for p in suggestions:
                    combo = PREFIX_TO_COMBO.get(p)
                    named.append(f"--compiler {combo[0]} --build-type {combo[1]}" if combo else p)
                print(f"[*] Tip: detected build(s): {', '.join(named)} — rerun with the matching --compiler/--build-type if different from the current one")
            print(f"[*] The required build folder for this test is missing — build it, e.g.: cmake --preset <preset> && cmake --build build/<preset>")
        else:
            print(f"[*] No compiled DissertationProject binaries found under build/ — build one first (e.g. cmake --preset <preset> && cmake --build build/<preset>, or use --auto-build)")
        return None

    cli_preset = PRESET_CLI_MAP.get(preset, preset.lower())

    cmd = [
        binary_path,
        "--preset", cli_preset,
        "--total", str(entity_count),
        "--benchmark-duration", str(duration),
        "--warmup", str(warmup),
        "--enable-profiling"
    ]

    if no_ui:
        cmd.append("--no-ui")

    if frametimes_csv_path:
        cmd.extend(["--frametimes-output", frametimes_csv_path])

    cmd += extra_args

    if timeout_sec is not None and timeout_sec > 0:
        timeout_desc = f"{timeout_sec:.1f}s"
    else:
        timeout_sec = None
        timeout_desc = "Disabled (Waiting indefinitely until benchmark exits)"

    print(f"\n[+] Executing: {' '.join(cmd)}")
    print(f"[*] Max Timeout Guard: {timeout_desc}")
    try:
        run_env = os.environ.copy()
        run_env["LIBDECOR_PLUGIN_DIR"] = "/nonexistent"
        res = subprocess.run(cmd, cwd=WORKSPACE_DIR, capture_output=True, text=True, timeout=timeout_sec, env=run_env)
        output = res.stdout + "\n" + res.stderr

        if console_log_path:
            with open(console_log_path, "w", encoding="utf-8") as f:
                f.write(output)

        if res.returncode != 0:
            print(f"[-] Benchmark exited with error code {res.returncode}")
            print(output[-500:])
            return None
        return parse_benchmark_output(output)
    except subprocess.TimeoutExpired:
        print(f"[-] Benchmark TIMED OUT (Exceeded max allowed {timeout_desc}). Terminated cleanly to continue next test.")
        return None
    except Exception as e:
        print(f"[-] Execution error: {e}")
        return None

def main():
    default_csv = os.path.join(os.path.dirname(os.path.abspath(__file__)), "main-performance-table.csv")
    parser = argparse.ArgumentParser(description="Automated Runner for Dissertation Benchmark Matrix")
    parser.add_argument("--csv", default=default_csv, help="Input template CSV path (read-only)")
    parser.add_argument("--output-dir", default=None, help="Root folder for benchmark run outputs (default: docs/benchmark_results/run_YYYY-MM-DD_HH-MM-SS)")
    parser.add_argument("--entity-count", type=int, default=None, help="Filter to a specific entity count. Default: run ALL entity scales.")
    parser.add_argument("--duration", type=float, default=30.0, help="Benchmark duration in seconds per run (default: 30.0)")
    parser.add_argument("--warmup", type=float, default=2.0, help="Warmup duration in seconds (default: 2.0)")
    parser.add_argument("--startup-grace", type=float, default=30.0, help="Allowed startup initialization grace in seconds (default: 30.0)")
    parser.add_argument("--timeout", type=float, default=None, help="Explicit timeout in seconds per benchmark (overrides dynamic duration+warmup+grace)")
    parser.add_argument("--no-timeout", action="store_true", help="Disable process execution timeout completely (wait indefinitely)")
    parser.add_argument("--cooldown", type=float, default=2.0, help="Cool-down rest period in seconds between tests (default: 2.0)")
    parser.add_argument("--no-ui", action="store_true", default=True, help="Disable ImGui UI rendering overlay (default: True)")
    parser.add_argument("--enable-ui", action="store_false", dest="no_ui", help="Enable ImGui UI rendering overlay")
    parser.add_argument("--force", action="store_true", help="Force rerun of already populated rows")
    parser.add_argument("--limit", type=int, default=None, help="Limit maximum number of tests to run (useful for rapid verification)")
    parser.add_argument("--compiler", choices=list(COMPILER_PROFILES.keys()), default=DEFAULT_COMPILER,
                        help=f"Compiler toolchain (default: {DEFAULT_COMPILER}): "
                             f"{', '.join(COMPILER_PROFILES.keys())} "
                             f"(gcc/clang target Linux; clang-windows/msvc target Windows)")
    parser.add_argument("--build-type", choices=["release", "debug"], default=DEFAULT_BUILD_TYPE,
                        help=f"Build configuration (default: {DEFAULT_BUILD_TYPE}). "
                             f"Note: this project defines Release presets only for Windows toolchains (no Debug variants)")
    parser.add_argument("--auto-build", action="store_true",
                        help="Automatically configure and build any missing presets required by the selected tests before running")
    parser.add_argument("--build-jobs", type=int, default=0,
                        help="Parallel jobs for cmake --build (default: auto-detect CPU count)")
    args = parser.parse_args()

    build_prefix = resolve_build_prefix(args.compiler, args.build_type)
    executable_map = build_executable_map(build_prefix)
    build_jobs = args.build_jobs if args.build_jobs > 0 else (os.cpu_count() or 4)

    if os.path.isabs(args.csv):
        csv_path = args.csv
    elif os.path.exists(args.csv):
        csv_path = os.path.abspath(args.csv)
    elif os.path.exists(os.path.join(os.path.dirname(os.path.abspath(__file__)), args.csv)):
        csv_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), args.csv)
    else:
        csv_path = os.path.join(WORKSPACE_DIR, args.csv)

    if not os.path.exists(csv_path):
        print(f"[-] Input CSV template not found: {csv_path}")
        sys.exit(1)

    if args.output_dir:
        run_dir = os.path.abspath(args.output_dir)
    else:
        timestamp_str = datetime.now().strftime("%Y-%m-%d_%H-%M-%S")
        run_dir = os.path.join(WORKSPACE_DIR, "docs/benchmark_results", f"run_{timestamp_str}")
    
    raw_base_dir = os.path.join(run_dir, "raw")
    os.makedirs(raw_base_dir, exist_ok=True)
    out_csv_path = os.path.join(run_dir, "main_performance_table.csv")

    if os.path.exists(out_csv_path):
        read_file = out_csv_path
    else:
        read_file = csv_path

    with open(read_file, "r", encoding="utf-8") as f:
        reader = list(csv.reader(f))

    table_header_idx = -1
    for i, row in enumerate(reader):
        if len(row) > 1 and row[0].strip() == "No" and "Benchmark Configuration" in row[1]:
            table_header_idx = i
            break

    if table_header_idx == -1:
        print("[-] Could not find table header row in CSV")
        sys.exit(1)

    data_start_idx = table_header_idx + 2
    selected_indices = []

    # Detect whether CSV layout has 27 columns (with CPU/GPU Architecture combination column)
    header_row = reader[table_header_idx + 1] if len(reader) > table_header_idx + 1 else []
    has_combo_col = any("CPU / GPU" in str(col) for col in header_row) or (len(header_row) > 5 and "/" in str(reader[data_start_idx][4])) if len(reader) > data_start_idx else True
    avg_ft_check_idx = 6 if has_combo_col else 5

    for i in range(data_start_idx, len(reader)):
        row = reader[i]
        if not row or len(row) < 5 or not row[0].strip().isdigit():
            continue
        
        row_entity_count = int(row[1].strip())
        if args.entity_count is not None and row_entity_count != args.entity_count:
            continue
        
        # Check if already populated
        if not args.force and len(row) > avg_ft_check_idx and row[avg_ft_check_idx].strip() != "":
            preset_name = PRESET_DISPLAY_MAP.get(row[5].strip(), row[5].strip()) if has_combo_col else row[4].strip()
            print(f"[*] Skipping already completed Test #{row[0].strip()} ({row[2].strip()} | {row[3].strip()} | {preset_name})")
            continue

        selected_indices.append(i)

    if args.limit is not None and args.limit > 0:
        selected_indices = selected_indices[:args.limit]

    # Auto-build: configure and build every preset required by the selected tests
    if args.auto_build and selected_indices:
        needed_presets = set()
        for row_idx in selected_indices:
            row = reader[row_idx]
            cpu_arch = row[2].strip()
            gpu_family = row[3].strip().split(" - ")[0].strip()  # e.g. "Traditional - UBO" -> "Traditional"
            needed_presets.add(f"{build_prefix}-{cpu_arch}-{gpu_family}")

        print(f"\n[*] Auto-build: {len(needed_presets)} preset(s) required for the selected tests")

        # Compiler availability guardrail before invoking cmake
        missing_tools = missing_compiler_tools(args.compiler)
        if missing_tools:
            if args.compiler == "msvc":
                print(f"[*] Warning: cl.exe not found on PATH — MSVC builds require the Visual Studio "
                      f"toolset (run from a Developer Command Prompt, or let CMake locate the VS installation)")
            else:
                print(f"[-] Compiler tool(s) not installed or not on PATH: {', '.join(missing_tools)}")
                print(f"[-] Install the '{args.compiler}' toolchain before using --auto-build")
                sys.exit(1)

        for preset in sorted(needed_presets):
            binary_path = os.path.join(WORKSPACE_DIR, "build", preset, BINARY_NAME)
            if os.path.isfile(binary_path):
                print(f"[*] Already built: build/{preset}/DissertationProject — skipping")
                continue
            if not build_preset(preset, build_jobs):
                print(f"\n[-] Auto-build FAILED for preset: {preset}")
                print(f"[-] Aborting session — fix the build error and rerun.")
                sys.exit(1)

    target_str = f"{args.entity_count} entities" if args.entity_count is not None else "ALL Entity Scales (1k -> 1M)"
    if args.limit is not None:
        target_str += f" [Limited to {len(selected_indices)} tests]"

    if args.no_timeout:
        effective_timeout = None
        timeout_summary = "DISABLED (Wait Indefinitely)"
    elif args.timeout is not None:
        effective_timeout = args.timeout
        timeout_summary = f"Explicit {effective_timeout:.1f}s"
    else:
        effective_timeout = args.duration + args.warmup + args.startup_grace
        timeout_summary = f"{effective_timeout:.1f}s ({args.duration}s duration + {args.warmup}s warmup + {args.startup_grace}s startup grace)"

    # ------------------------------------------------------------------
    # Update the metadata header so the output CSV reflects the actual
    # parameters of this run (the template's values are only defaults).
    # Existing rows are updated in place; missing ones are inserted once
    # below the metadata block (selected_indices are shifted accordingly).
    # ------------------------------------------------------------------
    selected_scales = sorted({int(reader[i][1].strip()) for i in selected_indices})
    scale_str = ", ".join(str(s) for s in selected_scales) if selected_scales else (
        f"{args.entity_count}" if args.entity_count is not None else "ALL (1k -> 1M)")

    run_details = [
        ("Entity Scale", scale_str),
        ("Warmup Duration (seconds)", f"{args.warmup:g}"),
        ("Test Duration (seconds)", f"{args.duration:g}"),
        ("Run Timestamp", datetime.now().strftime("%Y-%m-%d %H:%M:%S")),
        ("Compiler / Build Type", f"{args.compiler} / {build_prefix}"),
        ("Max Timeout Guard", timeout_summary),
        ("Thermal Cooldown (seconds)", f"{args.cooldown:g}"),
        ("UI Rendering", "Disabled" if args.no_ui else "Enabled"),
    ]

    def find_meta_row(label):
        for i in range(table_header_idx):
            if reader[i] and reader[i][0].strip() == label:
                return i
        return None

    anchor_row = find_meta_row("Entity Scale")
    meta_width = len(reader[anchor_row]) if anchor_row is not None else 27

    new_rows = []
    for label, value in run_details:
        idx = find_meta_row(label)
        if idx is not None:
            reader[idx][1] = value
            if len(reader[idx]) < meta_width:
                reader[idx].extend([""] * (meta_width - len(reader[idx])))
        else:
            new_rows.append([label, value] + [""] * (meta_width - 2))

    if new_rows:
        anchor = find_meta_row("Test Duration (seconds)")
        if anchor is None:
            anchor = table_header_idx - 1
        reader[anchor + 1:anchor + 1] = new_rows
        selected_indices = [i + len(new_rows) for i in selected_indices]

    print(f"\n================================================================================")
    print(f"[*] BENCHMARK SESSION INITIALIZED")
    print(f"[*] Run Directory     : {run_dir}")
    print(f"[*] Compiler          : {args.compiler} ({COMPILER_PROFILES[args.compiler]['platform']} toolchain)")
    print(f"[*] Build Type        : {args.build_type} ({build_prefix})")
    print(f"[*] Output Summary CSV: {out_csv_path}")
    print(f"[*] Target Scope      : {target_str}")
    print(f"[*] Configurations    : {len(selected_indices)} tests to run")
    print(f"[*] Duration / Warmup : {args.duration}s / {args.warmup}s")
    print(f"[*] Max Timeout Guard : {timeout_summary}")
    print(f"[*] Thermal Cooldown  : {args.cooldown}s between tests")
    print(f"[*] UI Rendering Mode : {'Disabled' if args.no_ui else 'Enabled'}")
    print(f"================================================================================\n")

    with open(out_csv_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerows(reader)

    for step, row_idx in enumerate(selected_indices, 1):
        row = reader[row_idx]
        test_no = row[0].strip()
        entity_count = int(row[1].strip())
        cpu_arch = row[2].strip()
        gpu_arch = row[3].strip()

        if has_combo_col:
            combo_arch = row[4].strip() if row[4].strip() else f"{cpu_arch} / {gpu_arch}"
            row[4] = combo_arch
            preset_display = row[5].strip()
        else:
            combo_arch = f"{cpu_arch} / {gpu_arch}"
            preset_display = row[4].strip()

        cli_preset = PRESET_CLI_MAP.get(preset_display, preset_display.lower())

        scale_str = format_entity_str(entity_count)
        gpu_safe = gpu_arch.replace(" - ", "-").replace(" ", "")
        test_raw_dir = os.path.join(raw_base_dir, scale_str, cpu_arch, gpu_safe, cli_preset)
        os.makedirs(test_raw_dir, exist_ok=True)

        frametimes_file = os.path.join(test_raw_dir, "frametimes.csv")
        console_log_file = os.path.join(test_raw_dir, "console.log")

        print(f"--------------------------------------------------------------------------------")
        print(f"[{step}/{len(selected_indices)}] Running Test #{test_no}: {entity_count} Entities | {cpu_arch} | {gpu_arch} | {preset_display}")
        print(f"[*] Raw Folder: {test_raw_dir}")
        print(f"--------------------------------------------------------------------------------")

        metrics = run_single_benchmark(
            cpu_arch=cpu_arch,
            gpu_arch=gpu_arch,
            preset=cli_preset,
            entity_count=entity_count,
            duration=args.duration,
            warmup=args.warmup,
            timeout_sec=effective_timeout,
            no_ui=args.no_ui,
            frametimes_csv_path=frametimes_file,
            console_log_path=console_log_file,
            executable_map=executable_map,
            compiler=args.compiler
        )

        target_len = 27 if has_combo_col else 26
        while len(row) < target_len:
            row.append("")

        base_offset = 6 if has_combo_col else 5

        if metrics:
            row[base_offset + 0] = str(metrics.get("avg_ft", ""))
            row[base_offset + 1] = str(metrics.get("min_ft", ""))
            row[base_offset + 2] = str(metrics.get("max_ft", ""))
            row[base_offset + 3] = str(metrics.get("std_ft", ""))
            row[base_offset + 4] = str(metrics.get("avg_fps", ""))
            row[base_offset + 5] = str(metrics.get("low1_fps", ""))
            row[base_offset + 6] = str(metrics.get("low01_fps", ""))
            row[base_offset + 7] = str(metrics.get("gpu_time", ""))
            row[base_offset + 8] = str(metrics.get("draw_calls", ""))
            row[base_offset + 9] = str(metrics.get("cpu_active", ""))
            row[base_offset + 10] = str(metrics.get("cpu_wait", ""))

            scopes = metrics.get("scopes", [])
            for s_idx in range(5):
                desc_col = (base_offset + 11) + (s_idx * 2)
                time_col = (base_offset + 12) + (s_idx * 2)
                if s_idx < len(scopes):
                    row[desc_col] = scopes[s_idx][0]
                    row[time_col] = scopes[s_idx][1]
                else:
                    row[desc_col] = ""
                    row[time_col] = ""

            print(f"[✓] Test #{test_no} Succeeded -> Avg FPS: {row[base_offset+4]} | 1% Low: {row[base_offset+5]} | CPU Active: {row[base_offset+9]} ms | GPU: {row[base_offset+7]} ms")
        else:
            print(f"[✗] Test #{test_no} FAILED / TIMED OUT -> Marked as 0 FPS.")
            row[base_offset + 0] = "0.00"   # avg_ft
            row[base_offset + 1] = "0.00"
            row[base_offset + 2] = "0.00"
            row[base_offset + 3] = "0.00"
            row[base_offset + 4] = "0.00"   # avg_fps
            row[base_offset + 5] = "0.00"   # 1% low
            row[base_offset + 6] = "0.00"   # 0.1% low
            row[base_offset + 7] = "0.00"   # gpu_time
            row[base_offset + 8] = "0"      # draw calls
            row[base_offset + 9] = "0.00"   # cpu_active
            row[base_offset + 10] = "0.00"  # cpu_wait

        with open(out_csv_path, "w", newline="", encoding="utf-8") as f:
            writer = csv.writer(f)
            writer.writerows(reader)
    
        # Thermal rest cooldown between tests
        if args.cooldown > 0 and step < len(selected_indices):
            print(f"[*] Cooling down for {args.cooldown:.1f}s...")
            time.sleep(args.cooldown)

    print(f"\n================================================================================")
    print(f"[★] BENCHMARK EXECUTION SESSION COMPLETED!")
    print(f"[*] Final Main Summary CSV  : {out_csv_path}")
    print(f"[*] Raw Test Artifacts Tree : {raw_base_dir}")
    print(f"================================================================================\n")

if __name__ == "__main__":
    main()
