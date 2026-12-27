#!/usr/bin/env python3
"""
Intel VTune Profiling Automation Suite for MSc Dissertation Benchmark Matrix.
Orchestrates targeted hardware-counter collections (memory-access, uarch-exploration, hotspots)
to validate CPU cache locality, memory wall latency, and driver command recording.
"""

import os
import sys
import time
import subprocess
import argparse
import csv
import re
from datetime import datetime
from typing import Dict, Any, List, Optional

VTUNE_BIN = os.environ.get("VTUNE_BIN", "/opt/intel/oneapi/vtune/latest/bin64/vtune")
WORKSPACE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTPUT_BASE_DIR = os.path.join(WORKSPACE_DIR, "docs", "benchmark_results", "vtune_profiles")

# Executable mappings based on matrix configurations
EXECUTABLE_MAP = {
    ("OOP", "Traditional - Push Constants"): ("build/Release-GCC-Linux-OOP-Traditional/DissertationProject", ["--render-mode", "push"]),
    ("OOP", "Traditional - UBO"): ("build/Release-GCC-Linux-OOP-Traditional/DissertationProject", ["--render-mode", "ubo"]),
    ("OOP", "Traditional - Instanced"): ("build/Release-GCC-Linux-OOP-Traditional/DissertationProject", ["--render-mode", "instanced"]),
    ("OOP", "Bindless"): ("build/Release-GCC-Linux-OOP-Bindless/DissertationProject", []),
    ("DOP", "Traditional - Push Constants"): ("build/Release-GCC-Linux-DOP-Traditional/DissertationProject", ["--render-mode", "push"]),
    ("DOP", "Traditional - UBO"): ("build/Release-GCC-Linux-DOP-Traditional/DissertationProject", ["--render-mode", "ubo"]),
    ("DOP", "Traditional - Instanced"): ("build/Release-GCC-Linux-DOP-Traditional/DissertationProject", ["--render-mode", "instanced"]),
    ("DOP", "Bindless"): ("build/Release-GCC-Linux-DOP-Bindless/DissertationProject", []),
}

# The 6 Canonical Target Experiments for Dissertation Hardware Validation
EXPERIMENTS = [
    {
        "id": 1,
        "name": "OOP_CPUStress_Cache_Analysis",
        "description": "OOP pointer-chasing memory hierarchy and cache miss analysis under heavy mathematical simulation.",
        "arch": "OOP",
        "pipeline": "Bindless",
        "preset": "cpu_stress",
        "analysis_type": "memory-access",
        "target_metric": "L1/L2/LLC Data Cache Miss Ratio, DRAM Bound %"
    },
    {
        "id": 2,
        "name": "DOP_CPUStress_Cache_Analysis",
        "description": "DOP contiguous arrays memory hierarchy and cache hit analysis under heavy mathematical simulation.",
        "arch": "DOP",
        "pipeline": "Bindless",
        "preset": "cpu_stress",
        "analysis_type": "memory-access",
        "target_metric": "L1/L2/LLC Data Cache Miss Ratio, DRAM Bound %"
    },
    {
        "id": 3,
        "name": "OOP_Dynamic_Allocation_Overhead",
        "description": "OOP heap allocation, deallocation churn, and memory latency under continuous entity creation/deletion.",
        "arch": "OOP",
        "pipeline": "Bindless",
        "preset": "dynamic",
        "analysis_type": "memory-access",
        "target_metric": "Memory Latency, Memory Footprint, Allocation Stalls"
    },
    {
        "id": 4,
        "name": "DOP_Dynamic_SwapAndPop_Efficiency",
        "description": "DOP dense O(1) swap-and-pop reuse under continuous entity creation/deletion.",
        "arch": "DOP",
        "pipeline": "Bindless",
        "preset": "dynamic",
        "analysis_type": "memory-access",
        "target_metric": "Memory Latency, Memory Footprint, Allocation Stalls"
    },
    {
        "id": 5,
        "name": "DOP_MixedAAA_PushConstants_DriverOverhead",
        "description": "Driver-level API command buffer recording overhead under traditional push constants (one draw call per entity).",
        "arch": "DOP",
        "pipeline": "Traditional - Push Constants",
        "preset": "mixed_aaa",
        "analysis_type": "hotspots",
        "target_metric": "libvulkan.so and driver execution percentage vs simulation"
    },
    {
        "id": 6,
        "name": "DOP_MixedAAA_Bindless_CommandEfficiency",
        "description": "Host-driven command recording efficiency under modern bindless rendering (one draw call per active mesh bucket).",
        "arch": "DOP",
        "pipeline": "Bindless",
        "preset": "mixed_aaa",
        "analysis_type": "hotspots",
        "target_metric": "User space retiring execution vs driver command submission"
    },
]

def ensure_perf_event_paranoid():
    try:
        with open("/proc/sys/kernel/perf_event_paranoid", "r") as f:
            val = int(f.read().strip())
        if val > 0:
            print("[*] Checking kernel.perf_event_paranoid: currently set to", val)
            print("[*] Automatically configuring kernel.perf_event_paranoid=0 for hardware PMU sampling...")
            ret = subprocess.run(["sudo", "sysctl", "-w", "kernel.perf_event_paranoid=0"], check=False)
            if ret.returncode != 0:
                print("[-] Warning: Failed to set kernel.perf_event_paranoid=0 automatically.")
                print("    Please execute manually: sudo sysctl -w kernel.perf_event_paranoid=0")
            else:
                print("[+] Successfully configured kernel.perf_event_paranoid=0.")
        else:
            print("[+] kernel.perf_event_paranoid=0 already set (hardware PMU access enabled).")
    except Exception as e:
        print(f"[-] Warning reading perf_event_paranoid: {e}")

def check_environment():
    ensure_perf_event_paranoid()
    if not os.path.exists(VTUNE_BIN):
        print(f"[-] Error: Intel VTune binary not found at: {VTUNE_BIN}")
        print("    Please ensure Intel oneAPI Base Toolkit / VTune is properly installed.")
        sys.exit(1)
    
    # Check binary executables
    for (arch, pipe), (bin_rel, _) in EXECUTABLE_MAP.items():
        full_p = os.path.join(WORKSPACE_DIR, bin_rel)
        if not os.path.exists(full_p):
            print(f"[-] Error: Benchmark binary missing: {full_p}")
            print("    Please compile the release configurations via CMake before profiling.")
            sys.exit(1)
    
    os.makedirs(OUTPUT_BASE_DIR, exist_ok=True)
    print(f"[+] Verified environment: Intel VTune CLI and all target binaries present.")

def list_experiments():
    print("\n" + "=" * 95)
    print("CANONICAL VTUNE DISSERTATION EXPERIMENTS")
    print("=" * 95)
    for exp in EXPERIMENTS:
        print(f" [{exp['id']}] {exp['name']}")
        print(f"     Config   : {exp['arch']} | {exp['pipeline']} | Preset: {exp['preset']}")
        print(f"     Analysis : vtune -collect {exp['analysis_type']}")
        print(f"     Target   : {exp['target_metric']}")
        print(f"     Purpose  : {exp['description']}")
        print("-" * 95)

def run_experiment(exp: Dict[str, Any], scale: int, duration: float, warmup: float, dry_run: bool = False):
    exp_id = exp["id"]
    exp_name = exp["name"]
    arch = exp["arch"]
    pipe = exp["pipeline"]
    preset = exp["preset"]
    analysis_type = exp["analysis_type"]

    bin_rel, extra_args = EXECUTABLE_MAP[(arch, pipe)]
    target_bin = os.path.join(WORKSPACE_DIR, bin_rel)

    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    result_dir_name = f"exp{exp_id}_{exp_name}_{scale}_{timestamp}"
    result_dir = os.path.join(OUTPUT_BASE_DIR, result_dir_name)

    # Engine command
    engine_cmd = [
        target_bin,
        "--preset", preset,
        "--total", str(scale),
        "--benchmark-duration", str(duration),
        "--warmup", str(warmup),
        "--enable-profiling",
        "--no-ui"
    ] + extra_args

    # VTune collect command
    vtune_cmd = [
        VTUNE_BIN,
        "-collect", analysis_type,
        "-result-dir", result_dir,
        "-data-limit=0",
        "--"
    ] + engine_cmd

    print("\n" + "=" * 90)
    print(f"EXECUTING EXPERIMENT {exp_id}: {exp_name}")
    print(f"Configuration: {arch} | {pipe} | Preset: {preset} | Scale: {scale} entities")
    print(f"Analysis Type: {analysis_type} | Duration: {duration}s (+ {warmup}s warmup)")
    print(f"Output Path  : {result_dir}")
    print("=" * 90)

    if dry_run:
        print("[DRY-RUN] Would execute:")
        print(" ".join(vtune_cmd))
        return

    start_time = time.time()
    # Pass clean windowing environment to disable libdecor-gtk deadlocks on Wayland
    run_env = os.environ.copy()
    run_env["LIBDECOR_PLUGIN_DIR"] = "/nonexistent" # Disables GTK decoration plugin that causes Wayland deadlock
    try:
        res = subprocess.run(vtune_cmd, cwd=WORKSPACE_DIR, env=run_env)
        elapsed = time.time() - start_time
        if res.returncode != 0:
            print(f"[-] VTune execution failed with code {res.returncode}")
            return
        print(f"[+] VTune collection completed successfully in {elapsed:.2f} seconds.")
    except Exception as e:
        print(f"[-] Exception during VTune run: {e}")
        return

    # Generate CSV Summary Report
    summary_csv = os.path.join(result_dir, "summary_report.csv")
    report_cmd = [
        VTUNE_BIN,
        "-report", "summary",
        "-result-dir", result_dir,
        "-format", "csv",
        "-report-output", summary_csv
    ]
    print(f"[+] Generating summary report at: {summary_csv}")
    subprocess.run(report_cmd, cwd=WORKSPACE_DIR, capture_output=True, text=True)

    # Print quick console summary
    text_report_cmd = [
        VTUNE_BIN,
        "-report", "summary",
        "-result-dir", result_dir,
        "-report-knob", "show-issues=false"
    ]
    summary_proc = subprocess.run(text_report_cmd, cwd=WORKSPACE_DIR, capture_output=True, text=True)
    if summary_proc.returncode == 0:
        lines = summary_proc.stdout.splitlines()
        print("\n--- Summary Highlights ---")
        for line in lines[:30]:
            if any(k in line for k in ["Elapsed Time", "Instructions per Cycle", "CPI", "Memory Bound", "L1", "L2", "LLC", "DRAM", "Execution", "Top Hotspots"]):
                print(f"  {line}")

def main():
    parser = argparse.ArgumentParser(description="Automated Intel VTune Profiling Suite for MSc Dissertation Matrix")
    parser.add_argument("--list", action="store_true", help="List all canonical experiments and exit")
    parser.add_argument("--run", type=str, default=None, help="Comma-separated IDs of experiments to run (e.g., '1,2' or 'all')")
    parser.add_argument("--scale", type=int, default=50000, help="Entity scale (default: 50,000)")
    parser.add_argument("--duration", type=float, default=6.0, help="Measurement duration in seconds (default: 6.0s)")
    parser.add_argument("--warmup", type=float, default=2.0, help="Warmup duration in seconds (default: 2.0s)")
    parser.add_argument("--dry-run", action="store_true", help="Print commands without executing")

    args = parser.parse_args()

    check_environment()

    if args.list or not args.run:
        list_experiments()
        if not args.run:
            print("\nUsage example:")
            print("  python3 scripts/run_vtune_matrix_experiments.py --run 1,2 --scale 50000 --duration 6.0")
            print("  python3 scripts/run_vtune_matrix_experiments.py --run all")
            return

    if args.run.lower() == "all":
        selected_ids = [exp["id"] for exp in EXPERIMENTS]
    else:
        try:
            selected_ids = [int(x.strip()) for x in args.run.split(",") if x.strip()]
        except ValueError:
            print(f"[-] Invalid --run argument: {args.run}. Must be numbers separated by commas or 'all'.")
            return

    for exp_id in selected_ids:
        matched = [e for e in EXPERIMENTS if e["id"] == exp_id]
        if not matched:
            print(f"[-] Warning: Experiment ID {exp_id} not found in catalog. Skipping.")
            continue
        run_experiment(matched[0], scale=args.scale, duration=args.duration, warmup=args.warmup, dry_run=args.dry_run)

if __name__ == "__main__":
    main()
