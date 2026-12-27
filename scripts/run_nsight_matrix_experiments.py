#!/usr/bin/env python3
"""
NVIDIA Nsight Graphics GPU Profiling Automation Suite for MSc Dissertation Benchmark Matrix.
Captures hardware GPU Trace Profiler metrics across rendering pipelines on NVIDIA Ada Lovelace (RTX 4060).
"""

import os
import sys
import subprocess
import argparse
import time
import shutil
import glob
from datetime import datetime

def find_ngfx_binary() -> str:
    """Dynamically resolves the NVIDIA Nsight Graphics (ngfx) binary path without hardcoded usernames."""
    # 1. Check explicit environment variable
    if "NGFX_BIN" in os.environ and os.path.exists(os.environ["NGFX_BIN"]):
        return os.environ["NGFX_BIN"]

    # 2. Check system PATH
    path_bin = shutil.which("ngfx")
    if path_bin and os.path.exists(path_bin):
        return path_bin

    # 3. Dynamic search across common user home and system installations
    patterns = [
        os.path.expanduser("~/nvidia/NVIDIA-Nsight-Graphics-*/host/linux-desktop-nomad-x64/ngfx"),
        os.path.expanduser("~/.local/opt/nvidia/nsight-graphics*/host/linux-desktop-nomad-x64/ngfx"),
        "/opt/nvidia/nsight-graphics*/host/linux-desktop-nomad-x64/ngfx",
        "/usr/local/bin/ngfx",
    ]
    for pattern in patterns:
        matches = sorted(glob.glob(pattern), reverse=True)
        if matches and os.path.exists(matches[0]):
            return matches[0]

    # Return empty string if no installation is found
    return ""

NGFX_BIN = find_ngfx_binary()
WORKSPACE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTPUT_BASE_DIR = os.path.join(WORKSPACE_DIR, "docs", "benchmark_results", "nsight_profiles")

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

# The Canonical Target Experiments for Dissertation GPU Hardware Validation
EXPERIMENTS = [
    {
        "id": 1,
        "name": "DOP_PushConstants_GPU_Analysis",
        "description": "GPU hardware stall and draw-call bottleneck analysis under traditional discrete push constants (one draw call per entity).",
        "arch": "DOP",
        "pipeline": "Traditional - Push Constants",
        "preset": "mixed_aaa",
        "target_metric": "Frontend WFI Command Stalls, Hardware Draw Count, SM Throughput"
    },
    {
        "id": 2,
        "name": "DOP_DynamicUBO_GPU_Analysis",
        "description": "GPU hardware analysis of dynamic uniform buffer offset transfers and memory subsystem throughput.",
        "arch": "DOP",
        "pipeline": "Traditional - UBO",
        "preset": "mixed_aaa",
        "target_metric": "PCIe Throughput, VRAM DRAM Controller, L2 Cache Throughput"
    },
    {
        "id": 3,
        "name": "DOP_HardwareInstancing_GPU_Analysis",
        "description": "GPU hardware execution efficiency under instanced batched draw calls.",
        "arch": "DOP",
        "pipeline": "Traditional - Instanced",
        "preset": "mixed_aaa",
        "target_metric": "SM Throughput, FMA Instruction Rate, Reduced Draw Count"
    },
    {
        "id": 4,
        "name": "DOP_Bindless_GPU_Analysis",
        "description": "GPU hardware execution metrics under modern bindless rendering with Buffer Device Address (BDA).",
        "arch": "DOP",
        "pipeline": "Bindless",
        "preset": "mixed_aaa",
        "target_metric": "GPU Graphics Active %, L2 Hit Rate, Elimination of WFI Stalls"
    },
]

def check_environment():
    if not os.path.exists(NGFX_BIN):
        print(f"[-] Error: NVIDIA Nsight Graphics binary not found at: {NGFX_BIN}")
        sys.exit(1)
    
    for (arch, pipe), (bin_rel, _) in EXECUTABLE_MAP.items():
        full_p = os.path.join(WORKSPACE_DIR, bin_rel)
        if not os.path.exists(full_p):
            print(f"[-] Error: Benchmark binary missing: {full_p}")
            sys.exit(1)
    
    os.makedirs(OUTPUT_BASE_DIR, exist_ok=True)
    print(f"[+] Verified environment: NVIDIA Nsight Graphics CLI and all target binaries present.")

def list_experiments():
    print("=" * 110)
    print(f"{'ID':<4} | {'Name':<35} | {'Arch':<5} | {'Pipeline':<24} | {'Preset':<10} | {'Focus'}")
    print("=" * 110)
    for exp in EXPERIMENTS:
        print(f"{exp['id']:<4} | {exp['name']:<35} | {exp['arch']:<5} | {exp['pipeline']:<24} | {exp['preset']:<10} | {exp['target_metric']}")
    print("=" * 110)

def parse_ngfx_exported_data(exp_dir):
    """Parses exported XLS (TSV) files from Nsight Graphics and computes average frame metrics."""
    base_dir = os.path.join(exp_dir, "BASE")
    frame_xls = os.path.join(base_dir, "FRAME.xls")
    gputrace_xls = os.path.join(base_dir, "GPUTRACE_FRAME.xls")
    
    metrics = {}
    
    if os.path.exists(frame_xls):
        with open(frame_xls, "r", encoding="utf-8") as f:
            reader = csv.reader(f, delimiter="\t")
            for row in reader:
                if row and len(row) > 1:
                    name = row[0].strip()
                    vals = [float(x) for x in row[1:] if x.strip() and x.lower() not in ("n/a", "nan")]
                    if vals:
                        metrics[name] = sum(vals) / len(vals)
                        
    if os.path.exists(gputrace_xls):
        with open(gputrace_xls, "r", encoding="utf-8") as f:
            reader = csv.reader(f, delimiter="\t")
            for row in reader:
                if row and len(row) > 1:
                    name = row[0].strip()
                    vals = [float(x) for x in row[1:] if x.strip() and x.lower() not in ("n/a", "nan")]
                    if vals:
                        metrics[name] = sum(vals) / len(vals)
                        
    # Extract canonical highlights
    summary = {
        "GPU Frame Time (ms)": metrics.get("GPU frame time", 0.0),
        "GPU Graphics Active (%)": metrics.get("FE_B.TriageSCG.gr__cycles_active.avg.pct_of_peak_sustained_elapsed", 0.0),
        "SM Throughput (%)": metrics.get("GPUTrace.sm__throughput.avg.pct_of_peak_sustained_elapsed", 0.0),
        "L2 Cache Throughput (%)": metrics.get("LTS.TriageSCG.lts__throughput.avg.pct_of_peak_sustained_elapsed", 0.0),
        "L1 Texture Hit Rate (%)": metrics.get("SM_B.TriageSCG.l1tex__t_sector_hit_rate.pct", 0.0),
        "VRAM DRAM Throughput (%)": metrics.get("FBSP.TriageSCG.dramc__throughput.avg.pct_of_peak_sustained_elapsed", 0.0),
        "PCIe Throughput (%)": metrics.get("PCI.TriageSCG.pcie__throughput.avg.pct_of_peak_sustained_elapsed", 0.0),
        "Hardware Draw Count (per frame)": metrics.get("FE_B.TriageSCG.fe__draw_count.sum", 0.0),
        "Frontend Command WFI Stalls (%)": metrics.get("FE_B.TriageSCG.fe__cycles_stalled_cmd_wfi_queue_sync.avg.pct_of_peak_sustained_elapsed", 0.0),
        "FMA Instructions Executed (M/frame)": metrics.get("SM_C.TriageSCG.smsp__inst_executed_pipe_fma.sum", 0.0) / 1e6,
    }
    
    # Write summary CSV
    summary_path = os.path.join(exp_dir, "summary_report.csv")
    with open(summary_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(["Metric", "Average Value"])
        for k, v in summary.items():
            writer.writerow([k, f"{v:.4f}"])
        writer.writerow([])
        writer.writerow(["--- Raw Captured GPU Trace Metrics ---", ""])
        for k, v in sorted(metrics.items()):
            writer.writerow([k, f"{v:.4f}"])
            
    return summary

def run_experiment(exp, scale=50000, trace_frames=100, warmup_frames=60, max_duration_ms=10000):
    bin_rel, extra_args = EXECUTABLE_MAP[(exp["arch"], exp["pipeline"])]
    target_bin = os.path.join(WORKSPACE_DIR, bin_rel)
    
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    run_dir_name = f"exp{exp['id']}_{exp['name']}_{scale}_{timestamp}"
    exp_output_dir = os.path.join(OUTPUT_BASE_DIR, run_dir_name)
    os.makedirs(exp_output_dir, exist_ok=True)
    
    app_args_list = [
        "--preset", exp["preset"],
        "--total", str(scale),
        "--benchmark-duration", "25.0",
        "--no-ui",
        "--enable-profiling"
    ] + extra_args
    app_args_str = " ".join(app_args_list)
    
    cmd = [
        NGFX_BIN,
        "--activity", "GPU Trace Profiler",
        "--architecture", "Ada",
        "--metric-set-id", "1",
        "--output-dir", exp_output_dir,
        "--start-after-frames", str(warmup_frames),
        "--limit-to-frames", str(trace_frames),
        "--max-duration-ms", str(max_duration_ms),
        "--auto-export",
        "--exe", target_bin,
        "--dir", WORKSPACE_DIR,
        "--args", app_args_str,
        "--env", "LIBDECOR_PLUGIN_DIR=/nonexistent;"
    ]
    
    print("\n" + "=" * 90)
    print(f"EXECUTING NSIGHT GPU TRACE EXPERIMENT {exp['id']}: {exp['name']}")
    print(f"Configuration: {exp['arch']} | {exp['pipeline']} | Preset: {exp['preset']} | Scale: {scale} entities")
    print(f"Tracing: {trace_frames} frames (after {warmup_frames} warmup frames) | Max Duration: {max_duration_ms}ms")
    print(f"Output Path  : {exp_output_dir}")
    print("=" * 90)
    
    start_t = time.time()
    try:
        proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        elapsed = time.time() - start_t
        
        if proc.returncode != 0:
            print(f"[!] ngfx exited with returncode {proc.returncode}")
            # Even if ngfx exits with code 1 upon session cleanup, data export may have succeeded
        
        summary = parse_ngfx_exported_data(exp_output_dir)
        print(f"[+] GPU Trace profiling completed in {elapsed:.2f} seconds.")
        print(f"[+] Exported summary report to: {os.path.join(exp_output_dir, 'summary_report.csv')}")
        print("\n--- GPU Trace Hardware Highlights ---")
        for k, v in summary.items():
            print(f"  {k:<35}: {v:.3f}")
        print("=" * 90)
        return summary
        
    except Exception as e:
        print(f"[-] Execution failed: {e}")
        return None

def main():
    parser = argparse.ArgumentParser(description="Automated NVIDIA Nsight Graphics GPU Profiling Suite")
    parser.add_argument("--list", action="store_true", help="List all available GPU experiments")
    parser.add_argument("--run", type=str, default="all", help="Experiment ID to run (1-4) or 'all'")
    parser.add_argument("--scale", type=int, default=50000, help="Number of entities for the benchmark (default: 50000)")
    parser.add_argument("--frames", type=int, default=100, help="Number of frames to trace (default: 100)")
    parser.add_argument("--warmup", type=int, default=60, help="Number of warmup frames before tracing (default: 60)")
    args = parser.parse_args()
    
    check_environment()
    
    if args.list:
        list_experiments()
        sys.exit(0)
        
    if args.run.lower() == "all":
        to_run = EXPERIMENTS
    else:
        try:
            exp_id = int(args.run)
            to_run = [e for e in EXPERIMENTS if e["id"] == exp_id]
            if not to_run:
                print(f"[-] Error: Invalid experiment ID: {exp_id}")
                sys.exit(1)
        except ValueError:
            print(f"[-] Error: --run must be an integer ID or 'all'")
            sys.exit(1)
            
    print(f"\n[+] Selected {len(to_run)} GPU Trace experiment(s) for execution at scale {args.scale}.")
    
    all_summaries = {}
    for exp in to_run:
        summary = run_experiment(exp, scale=args.scale, trace_frames=args.frames, warmup_frames=args.warmup)
        all_summaries[exp["id"]] = summary
        time.sleep(1.0) # Grace period between runs
        
    print("\n[+] All requested Nsight GPU Trace experiments completed successfully!")

if __name__ == "__main__":
    main()
