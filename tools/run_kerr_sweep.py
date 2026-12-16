#!/usr/bin/env python3
"""Run systematic Kerr spin, inclination, and tolerance sweeps via gr_raytracer."""

import argparse
import csv
import math
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from analyze_shadow import extract_shadow_metrics, parse_ppm  # noqa: E402


REPO_ROOT = TOOLS_DIR.parent
DEFAULT_EXE = REPO_ROOT / "build-mingw-release" / "gr_raytracer.exe"
MEAS_DIR = REPO_ROOT / "results" / "measurements"

CSV_FIELDS = [
    "sweep",
    "metric",
    "spin",
    "inclination_deg",
    "tol",
    "R_A",
    "R0",
    "offset_x",
    "offset_y",
    "sigma_R",
    "elapsed_s",
    "max_H_drift",
]


def parse_render_stats(stdout_text):
    """Extract RenderStats numeric fields from gr_raytracer stdout."""
    patterns = {
        "max_steps": r"MaxSteps:\s*(\d+)",
        "numerical_failures": r"NumericalFailures:\s*(\d+)",
        "max_H_drift": r"Max \|H\| drift:\s*([0-9eE+\-.]+)",
        "elapsed_s": r"Elapsed:\s*([0-9eE+\-.]+)\s*s",
    }
    parsed = {}
    for key, pat in patterns.items():
        match = re.search(pat, stdout_text)
        if not match:
            raise ValueError(f"Could not parse '{key}' from RenderStats output:\n{stdout_text}")
        val_str = match.group(1)
        parsed[key] = int(val_str) if key in ("max_steps", "numerical_failures") else float(val_str)
    return parsed


def run_single_render(exe_path, sweep_name, spin, inclination_deg, tol, out_ppm):
    """Run gr_raytracer for one configuration and return structured metrics."""
    inclination_rad = 1.48353 if abs(inclination_deg - 85.0) < 1e-9 else math.radians(inclination_deg)
    cmd = [
        str(exe_path),
        "--metric",
        "kerr",
        "--spin",
        f"{spin:.6g}",
        "--r",
        "40.0",
        "--inclination",
        f"{inclination_rad:.8f}",
        "--fov",
        "0.35",
        "--width",
        "256",
        "--height",
        "256",
        "--tol",
        f"{tol:.1e}",
        "--bg",
        "flat",
        "--aa",
        "1",
        "--out",
        str(out_ppm),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(
            f"gr_raytracer failed (rc={proc.returncode}) for spin={spin}, inc={inclination_deg}, tol={tol}:\n"
            f"STDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )

    stats = parse_render_stats(proc.stdout)
    if stats["numerical_failures"] > 0:
        raise RuntimeError(
            f"Non-zero NumericalFailures ({stats['numerical_failures']}) for spin={spin}, "
            f"inc={inclination_deg}, tol={tol}"
        )

    pixels = parse_ppm(str(out_ppm))
    shadow = extract_shadow_metrics(pixels)

    return {
        "sweep": sweep_name,
        "metric": "kerr",
        "spin": spin,
        "inclination_deg": inclination_deg,
        "tol": tol,
        "R_A": shadow["area_eq_radius"],
        "R0": shadow["r0"],
        "offset_x": shadow["offset_x"],
        "offset_y": shadow["offset_y"],
        "sigma_R": shadow["rms_residual"],
        "elapsed_s": stats["elapsed_s"],
        "max_H_drift": stats["max_H_drift"],
    }


def write_sweep_csv(rows, csv_path):
    """Write sweep records to CSV."""
    csv_path.parent.mkdir(parents=True, exist_ok=True)
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=CSV_FIELDS)
        writer.writeheader()
        for row in rows:
            writer.writerow(
                {
                    "sweep": row["sweep"],
                    "metric": row["metric"],
                    "spin": f"{row['spin']:.4g}",
                    "inclination_deg": f"{row['inclination_deg']:.4g}",
                    "tol": f"{row['tol']:.1e}",
                    "R_A": f"{row['R_A']:.6f}",
                    "R0": f"{row['R0']:.6f}",
                    "offset_x": f"{row['offset_x']:.6f}",
                    "offset_y": f"{row['offset_y']:.6f}",
                    "sigma_R": f"{row['sigma_R']:.6e}",
                    "elapsed_s": f"{row['elapsed_s']:.6f}",
                    "max_H_drift": f"{row['max_H_drift']:.6e}",
                }
            )


def _plot_dual_metric_panel(ax, x_vals, y_left, y_right, xlabel, left_label, right_label, title, log_x=False):
    """Render a clean dual-y-axis curve panel."""
    c_left = "#2563EB"
    c_right = "#DC2626"

    plot_fn = ax.semilogx if log_x else ax.plot
    line1 = plot_fn(x_vals, y_left, "o-", color=c_left, linewidth=2.0, markersize=6, label=left_label)
    ax.set_xlabel(xlabel)
    ax.set_ylabel(left_label, color=c_left)
    ax.tick_params(axis="y", labelcolor=c_left)
    ax.grid(True, which="both" if log_x else "major", linestyle="--", alpha=0.35)

    ax_r = ax.twinx()
    plot_r_fn = ax_r.semilogx if log_x else ax_r.plot
    line2 = plot_r_fn(x_vals, y_right, "s--", color=c_right, linewidth=2.0, markersize=6, label=right_label)
    ax_r.set_ylabel(right_label, color=c_right)
    ax_r.tick_params(axis="y", labelcolor=c_right)

    lines = line1 + line2
    labels = [ln.get_label() for ln in lines]
    ax.legend(lines, labels, loc="upper left", fontsize=8.5, framealpha=0.92)
    ax.set_title(title)
    return ax_r


def generate_kerr_study_plot(rows, out_png):
    """Create 3-panel Kerr shadow parameter study figure."""
    plt.rcParams.update(
        {
            "font.size": 10,
            "axes.titlesize": 11,
            "axes.labelsize": 10,
            "xtick.labelsize": 9,
            "ytick.labelsize": 9,
        }
    )

    spin_rows = [r for r in rows if r["sweep"] == "spin"]
    inc_rows = [r for r in rows if r["sweep"] == "inclination"]
    tol_rows = [r for r in rows if r["sweep"] == "tolerance"]

    fig, axes = plt.subplots(1, 3, figsize=(16.5, 4.9), dpi=200)

    _plot_dual_metric_panel(
        axes[0],
        [r["spin"] for r in spin_rows],
        [r["offset_x"] for r in spin_rows],
        [r["sigma_R"] * 100.0 for r in spin_rows],
        xlabel=r"Dimensionless Spin $a / M$",
        left_label=r"Centroid Shift $\Delta x$ [px]",
        right_label=r"Circularity Residual $\sigma_R$ [%]",
        title=r"Spin Sweep ($\theta_0 = 85^\circ$, tol=$10^{-7}$)",
    )

    _plot_dual_metric_panel(
        axes[1],
        [r["inclination_deg"] for r in inc_rows],
        [r["offset_x"] for r in inc_rows],
        [r["sigma_R"] * 100.0 for r in inc_rows],
        xlabel=r"Observer Inclination $\theta_0$ [deg]",
        left_label=r"Centroid Shift $\Delta x$ [px]",
        right_label=r"Circularity Residual $\sigma_R$ [%]",
        title=r"Inclination Sweep ($a/M = 0.9$, tol=$10^{-7}$)",
    )

    ax_r3 = _plot_dual_metric_panel(
        axes[2],
        [r["tol"] for r in tol_rows],
        [r["R_A"] for r in tol_rows],
        [r["sigma_R"] * 100.0 for r in tol_rows],
        xlabel=r"Integrator Tolerance (abs = rel)",
        left_label=r"Area Radius $R_A$ [px]",
        right_label=r"Circularity Residual $\sigma_R$ [%]",
        title=r"Tolerance Convergence ($a/M = 0.9$, $85^\circ$)",
        log_x=True,
    )
    axes[2].invert_xaxis()
    # Keep R_A scale readable if convergence variation is tiny
    ra_vals = np.array([r["R_A"] for r in tol_rows])
    ra_span = float(np.max(ra_vals) - np.min(ra_vals))
    if ra_span < 0.2:
        ra_mid = float(np.mean(ra_vals))
        axes[2].set_ylim(ra_mid - 0.15, ra_mid + 0.15)
    sig_vals = np.array([r["sigma_R"] * 100.0 for r in tol_rows])
    if float(np.max(sig_vals) - np.min(sig_vals)) < 0.1:
        sig_mid = float(np.mean(sig_vals))
        ax_r3.set_ylim(max(0.0, sig_mid - 0.1), sig_mid + 0.1)

    fig.tight_layout()
    out_png.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_png, dpi=200)
    plt.close(fig)


def print_markdown_summary(rows):
    """Print a crisp Markdown summary table of all sweep runs."""
    print("\n| Sweep | Spin a/M | Inclination (deg) | Tol | R_A (px) | R0 (px) | offset_x (px) | offset_y (px) | sigma_R | Max |H| drift | Elapsed (s) |")
    print("| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
    for r in rows:
        print(
            f"| {r['sweep']} | {r['spin']:.2f} | {r['inclination_deg']:.0f} | {r['tol']:.0e} | "
            f"{r['R_A']:.3f} | {r['R0']:.3f} | {r['offset_x']:+.3f} | {r['offset_y']:+.3f} | "
            f"{r['sigma_R']:.4e} | {r['max_H_drift']:.2e} | {r['elapsed_s']:.3f} |"
        )


def main(argv=None):
    parser = argparse.ArgumentParser(description="Run Kerr parameter sweeps and generate shadow study.")
    parser.add_argument(
        "--exe",
        type=Path,
        default=DEFAULT_EXE,
        help=f"Path to gr_raytracer executable (default: {DEFAULT_EXE})",
    )
    args = parser.parse_args(argv)

    exe_path = args.exe.resolve()
    if not exe_path.is_file():
        print(f"Error: executable not found at {exe_path}", file=sys.stderr)
        return 1

    MEAS_DIR.mkdir(parents=True, exist_ok=True)

    sweep_configs = []
    for a in (0.0, 0.3, 0.6, 0.9, 0.98):
        sweep_configs.append(("spin", a, 85.0, 1e-7))
    for theta_deg in (15.0, 45.0, 85.0):
        sweep_configs.append(("inclination", 0.9, theta_deg, 1e-7))
    for tol in (1e-5, 1e-7, 1e-9):
        sweep_configs.append(("tolerance", 0.9, 85.0, tol))

    rows = []
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp_path = Path(tmpdir)
        for idx, (sweep_name, spin, inc_deg, tol) in enumerate(sweep_configs):
            out_ppm = tmp_path / f"sweep_{idx}_{sweep_name}_a{spin}_inc{inc_deg}_tol{tol:.0e}.ppm"
            row = run_single_render(exe_path, sweep_name, spin, inc_deg, tol, out_ppm)
            rows.append(row)

    csv_path = MEAS_DIR / "kerr_sweep.csv"
    write_sweep_csv(rows, csv_path)

    plot_path = MEAS_DIR / "kerr_shadow_study.png"
    generate_kerr_study_plot(rows, plot_path)

    print_markdown_summary(rows)
    print(f"\nSaved sweep CSV to: {csv_path}")
    print(f"Saved sweep figure to: {plot_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
