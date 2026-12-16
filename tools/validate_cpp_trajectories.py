#!/usr/bin/env python3
"""Cross-validate C++ Schwarzschild null geodesic trajectories against SciPy DOP853."""

import argparse
import csv
import os
import subprocess
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from scipy.integrate import solve_ivp


REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_EXE = REPO_ROOT / "build-mingw-release" / "gr_raytracer.exe"
TRAJ_DIR = REPO_ROOT / "results" / "trajectories"
MEAS_DIR = REPO_ROOT / "results" / "measurements"
B_LIST = [4.5, 6.0, 10.0, 50.0, 100.0]
M_BH = 1.0
CAPTURE_STOP_R = 2.05


def schwarzschild_hamiltonian_rhs(_lam, y, mass=M_BH):
    """Right-hand side of the 4D Schwarzschild Hamiltonian system (signature -+++)."""
    _t, r, theta, _phi, pt, pr, ptheta, pphi = y
    f = 1.0 - (2.0 * mass) / r
    sin_th = np.sin(theta)
    cos_th = np.cos(theta)
    sin2 = sin_th * sin_th
    df_dr = (2.0 * mass) / (r * r)

    dt = -pt / f
    dr = f * pr
    dtheta = ptheta / (r * r)
    dphi = pphi / (r * r * sin2)

    dpt = 0.0
    dpr = -0.5 * (
        (df_dr / (f * f)) * pt * pt
        + df_dr * pr * pr
        - (2.0 / (r * r * r)) * ptheta * ptheta
        - (2.0 / (r * r * r * sin2)) * pphi * pphi
    )
    dptheta = (cos_th / (r * r * sin2 * sin_th)) * pphi * pphi
    dpphi = 0.0
    return [dt, dr, dtheta, dphi, dpt, dpr, dptheta, dpphi]


def run_cpp_export(exe_path, b_val, r_obs, csv_path, tol=1e-10):
    """Invoke gr_raytracer.exe --export-ray to generate a trajectory CSV."""
    cmd = [
        str(exe_path),
        "--metric",
        "schwarzschild",
        "--r",
        f"{r_obs:.15g}",
        "--tol",
        f"{tol:.15g}",
        "--export-ray",
        str(csv_path),
        "--ray-b",
        f"{b_val:.15g}",
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(
            f"gr_raytracer failed for b={b_val} (rc={proc.returncode}):\n"
            f"STDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    return proc.stdout


def load_trajectory_csv(csv_path):
    """Load exported trajectory CSV columns into a dict of NumPy arrays."""
    cols = {
        "step": [],
        "t": [],
        "r": [],
        "theta": [],
        "phi": [],
        "pt": [],
        "pr": [],
        "ptheta": [],
        "pphi": [],
        "H": [],
    }
    with open(csv_path, "r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        for row in reader:
            cols["step"].append(int(row["step"]))
            for key in ("t", "r", "theta", "phi", "pt", "pr", "ptheta", "pphi", "H"):
                cols[key].append(float(row[key]))
    if not cols["step"]:
        raise ValueError(f"Trajectory CSV is empty: {csv_path}")
    return {k: np.asarray(v) for k, v in cols.items()}


def _hermite_eval(x0, x1, y0, y1, dy0, dy1, s):
    """Evaluate cubic Hermite interpolant and derivative on s in [0, 1]."""
    h = x1 - x0
    s2 = s * s
    s3 = s2 * s
    h00 = 2.0 * s3 - 3.0 * s2 + 1.0
    h10 = s3 - 2.0 * s2 + s
    h01 = -2.0 * s3 + 3.0 * s2
    h11 = s3 - s2
    val = h00 * y0 + h10 * h * dy0 + h01 * y1 + h11 * h * dy1
    return val


def interpolate_phi_at_radius(traj, idx0, idx1, r_target, mass=M_BH):
    """Interpolate phi at exact r_target along segment [idx0, idx1] using cubic Hermite in t."""
    t0, t1 = traj["t"][idx0], traj["t"][idx1]
    r0, r1 = traj["r"][idx0], traj["r"][idx1]
    phi0, phi1 = traj["phi"][idx0], traj["phi"][idx1]
    th0, th1 = traj["theta"][idx0], traj["theta"][idx1]
    pt0, pt1 = traj["pt"][idx0], traj["pt"][idx1]
    pr0, pr1 = traj["pr"][idx0], traj["pr"][idx1]
    pphi0, pphi1 = traj["pphi"][idx0], traj["pphi"][idx1]

    f0 = 1.0 - 2.0 * mass / r0
    f1 = 1.0 - 2.0 * mass / r1
    dr_dt0 = -(f0 * f0 * pr0) / pt0
    dr_dt1 = -(f1 * f1 * pr1) / pt1
    dphi_dt0 = -(f0 * pphi0) / (r0 * r0 * (np.sin(th0) ** 2) * pt0)
    dphi_dt1 = -(f1 * pphi1) / (r1 * r1 * (np.sin(th1) ** 2) * pt1)

    if abs(r1 - r0) < 1e-15:
        return float(phi1)

    lo, hi = 0.0, 1.0
    increasing = r1 > r0
    for _ in range(60):
        mid = 0.5 * (lo + hi)
        r_mid = _hermite_eval(t0, t1, r0, r1, dr_dt0, dr_dt1, mid)
        if (r_mid < r_target) == increasing:
            lo = mid
        else:
            hi = mid
    s_star = 0.5 * (lo + hi)
    return float(_hermite_eval(t0, t1, phi0, phi1, dphi_dt0, dphi_dt1, s_star))


def integrate_scipy_reference(row0, r_init):
    """Integrate the 4D Schwarzschild Hamiltonian ODE with SciPy DOP853."""
    def event_capture(_lam, y):
        return y[1] - CAPTURE_STOP_R

    event_capture.terminal = True
    event_capture.direction = -1

    def event_escape(_lam, y):
        return y[1] - (r_init + 0.01)

    event_escape.terminal = True
    event_escape.direction = 1

    lam_max = max(500.0, 4.0 * r_init + 200.0)
    sol = solve_ivp(
        schwarzschild_hamiltonian_rhs,
        (0.0, lam_max),
        row0,
        method="DOP853",
        rtol=1e-12,
        atol=1e-13,
        events=[event_capture, event_escape],
        dense_output=True,
    )
    if not sol.success:
        raise RuntimeError(f"SciPy DOP853 failed: {sol.message}")

    captured = len(sol.t_events[0]) > 0
    escaped = len(sol.t_events[1]) > 0
    return sol, captured, escaped


def compute_deflection_angle(b, r_init, r_final, phi_0, phi_final):
    """Compute deflection angle alpha with finite-radius asymptotic correction."""
    arg_init = np.clip(b * np.sqrt(1.0 - 2.0 * M_BH / r_init) / r_init, -1.0, 1.0)
    arg_final = np.clip(b * np.sqrt(1.0 - 2.0 * M_BH / r_final) / r_final, -1.0, 1.0)
    return float((phi_final - phi_0) - np.pi + np.arcsin(arg_init) + np.arcsin(arg_final))


def generate_validation_plot(results, out_png):
    """Generate publication-grade 2-panel validation figure."""
    plt.rcParams.update(
        {
            "font.size": 10,
            "axes.titlesize": 11.5,
            "axes.labelsize": 10.5,
            "legend.fontsize": 8.5,
            "xtick.labelsize": 9,
            "ytick.labelsize": 9,
        }
    )

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12.6, 5.4), dpi=200)

    # Panel 1: 2D equatorial trajectories for b = 4.5, 6.0, 10.0
    colors = {4.5: "#DC2626", 6.0: "#2563EB", 10.0: "#059669"}
    horizon = plt.Circle((0.0, 0.0), 2.0 * M_BH, facecolor="#0F172A", edgecolor="#000000", zorder=5, label=r"Horizon $r_h = 2M$")
    theta_grid = np.linspace(0.0, 2.0 * np.pi, 300)
    ax1.add_patch(horizon)
    ax1.plot(
        3.0 * M_BH * np.cos(theta_grid),
        3.0 * M_BH * np.sin(theta_grid),
        linestyle=":",
        linewidth=1.5,
        color="#D97706",
        zorder=4,
        label=r"Photon sphere $r_{\mathrm{ph}} = 3M$",
    )

    for res in results:
        b = res["b"]
        if b not in colors:
            continue
        col = colors[b]
        traj = res["traj"]
        sol = res["scipy_sol"]

        x_cpp = traj["r"] * np.cos(traj["phi"])
        y_cpp = traj["r"] * np.sin(traj["phi"])

        t_dense = np.linspace(sol.t[0], sol.t[-1], 1200)
        y_dense = sol.sol(t_dense)
        x_sci = y_dense[1] * np.cos(y_dense[3])
        y_sci = y_dense[1] * np.sin(y_dense[3])

        tag = "captured" if res["expected_capture"] else "escaped"
        ax1.plot(x_cpp, y_cpp, color=col, linewidth=2.0, alpha=0.88, label=f"C++ b={b:g} ({tag})", zorder=3)
        ax1.plot(x_sci, y_sci, color="#111827", linestyle="--", linewidth=1.1, alpha=0.9, label=f"SciPy b={b:g}" if b == 4.5 else None, zorder=4)

    ax1.set_xlim(-42.0, 42.0)
    ax1.set_ylim(-42.0, 24.0)
    ax1.set_aspect("equal", adjustable="box")
    ax1.set_xlabel(r"$x / M = r \cos\phi$")
    ax1.set_ylabel(r"$y / M = r \sin\phi$")
    ax1.set_title("Equatorial Null Geodesics: C++ vs. SciPy DOP853")
    ax1.grid(True, linestyle="--", alpha=0.35)
    ax1.legend(loc="upper left", framealpha=0.92, ncol=1)

    # Panel 2: Deflection angle alpha(b)
    escaped_res = [r for r in results if not r["expected_capture"]]
    b_arr = np.array([r["b"] for r in escaped_res])
    a_cpp = np.array([r["alpha_cpp"] for r in escaped_res])
    a_sci = np.array([r["alpha_scipy"] for r in escaped_res])
    a_weak = 4.0 * M_BH / b_arr
    b_smooth = np.geomspace(5.8, 120.0, 200)

    ax2.loglog(b_smooth, 4.0 * M_BH / b_smooth, "--", color="#64748B", linewidth=1.6, label=r"Weak-field $4M/b$")
    ax2.loglog(b_arr, a_sci, "s", markersize=7.5, markerfacecolor="none", markeredgecolor="#111827", markeredgewidth=1.5, label="SciPy DOP853")
    ax2.loglog(b_arr, a_cpp, "o", markersize=5.2, color="#2563EB", label=r"C++ (`gr_raytracer`)")

    max_alpha_diff = max(r["alpha_diff"] for r in escaped_res)
    max_h_all = max(r["max_H"] for r in results)
    summary_text = (
        f"Max $|\\alpha_{{\\mathrm{{C++}}}} - \\alpha_{{\\mathrm{{SciPy}}}}|$ = {max_alpha_diff:.2e} rad\n"
        f"Max $|H|$ drift = {max_h_all:.2e}\n"
        f"Weak-field rel. err (b=100): {escaped_res[-1]['weak_rel_err']*100:.2f}%"
    )
    ax2.text(
        0.04,
        0.06,
        summary_text,
        transform=ax2.transAxes,
        fontsize=8.8,
        verticalalignment="bottom",
        bbox=dict(boxstyle="round,pad=0.45", facecolor="#F8FAFC", edgecolor="#CBD5E1", alpha=0.95),
    )

    ax2.set_xlabel(r"Impact Parameter $b / M$")
    ax2.set_ylabel(r"Deflection Angle $\alpha$ [rad]")
    ax2.set_title(r"Gravitational Deflection $\alpha(b)$ & Residual")
    ax2.grid(True, which="both", linestyle="--", alpha=0.35)
    ax2.legend(loc="upper right", framealpha=0.92)

    fig.tight_layout()
    out_png.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_png, dpi=200)
    plt.close(fig)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Validate C++ ray trajectories against SciPy DOP853.")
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

    TRAJ_DIR.mkdir(parents=True, exist_ok=True)
    MEAS_DIR.mkdir(parents=True, exist_ok=True)

    results = []
    all_passed = True

    print(f"Validating C++ trajectories using {exe_path}")
    print("-" * 96)

    for b in B_LIST:
        r_obs = max(40.0, 3.0 * b)
        b_str = f"{b:.1f}"
        csv_path = TRAJ_DIR / f"schwarzschild_b{b_str}.csv"

        run_cpp_export(exe_path, b, r_obs, csv_path, tol=1e-10)
        traj = load_trajectory_csv(csv_path)

        row0 = np.array(
            [
                traj["t"][0],
                traj["r"][0],
                traj["theta"][0],
                traj["phi"][0],
                traj["pt"][0],
                traj["pr"][0],
                traj["ptheta"][0],
                traj["pphi"][0],
            ],
            dtype=np.float64,
        )
        r_init = float(row0[1])
        phi_0 = float(row0[3])
        max_h = float(np.max(np.abs(traj["H"])))

        sol, scipy_cap, scipy_esc = integrate_scipy_reference(row0, r_init)
        expected_capture = b < 5.196152422706632

        r_cpp_final = float(traj["r"][-1])
        phi_cpp_final = float(traj["phi"][-1])
        r_sci_final = float(sol.y[1, -1])
        phi_sci_final = float(sol.y[3, -1])

        cpp_captured = r_cpp_final <= 2.1
        cpp_escaped = r_cpp_final >= r_init + 0.01

        h_ok = max_h < 1e-7
        class_ok = (
            (expected_capture and cpp_captured and scipy_cap and not scipy_esc)
            or ((not expected_capture) and cpp_escaped and scipy_esc and not scipy_cap)
        )

        if expected_capture:
            # Interpolate C++ trajectory at SciPy capture surface r = 2.05 if C++ stepped past it
            idx_cross = None
            for k in range(len(traj["r"]) - 1):
                if traj["r"][k] >= CAPTURE_STOP_R >= traj["r"][k + 1]:
                    idx_cross = k
                    break
            if idx_cross is not None:
                phi_cpp_cmp = interpolate_phi_at_radius(traj, idx_cross, idx_cross + 1, CAPTURE_STOP_R)
                r_cmp = CAPTURE_STOP_R
            else:
                phi_cpp_cmp = phi_cpp_final
                r_cmp = r_cpp_final
            phi_diff = abs(phi_cpp_cmp - phi_sci_final)
            endpoint_ok = phi_diff < 1e-4 and abs(r_cmp - r_sci_final) < 0.05
            alpha_cpp = None
            alpha_scipy = None
            alpha_diff = 0.0
            weak_rel_err = None
            print(
                f"b={b:5.1f} | CAPTURED | r_cpp={r_cpp_final:.4f}, r_sci={r_sci_final:.4f} | "
                f"|dphi|={phi_diff:.2e} | max|H|={max_h:.2e} | {'PASS' if (h_ok and class_ok and endpoint_ok) else 'FAIL'}"
            )
            if not (h_ok and class_ok and endpoint_ok):
                all_passed = False
        else:
            r_target = r_init + 0.01
            idx_cross = None
            for k in range(len(traj["r"]) - 1, 0, -1):
                if traj["r"][k - 1] < r_target <= traj["r"][k]:
                    idx_cross = k - 1
                    break
            if idx_cross is None:
                phi_cpp_esc = phi_cpp_final
                r_cpp_eval = r_cpp_final
            else:
                phi_cpp_esc = interpolate_phi_at_radius(traj, idx_cross, idx_cross + 1, r_target)
                r_cpp_eval = r_target

            phi_diff = abs(phi_cpp_esc - phi_sci_final)
            alpha_cpp = compute_deflection_angle(b, r_init, r_cpp_eval, phi_0, phi_cpp_esc)
            alpha_scipy = compute_deflection_angle(b, r_init, r_sci_final, phi_0, phi_sci_final)
            alpha_diff = abs(alpha_cpp - alpha_scipy)
            weak_pred = 4.0 * M_BH / b
            weak_rel_err = abs(alpha_cpp - weak_pred) / weak_pred

            weak_ok = True if b < 50.0 else (weak_rel_err < 0.08)
            endpoint_ok = phi_diff < 1e-4 and alpha_diff < 1e-4 and abs(r_cpp_eval - r_sci_final) < 1e-6

            status_ok = h_ok and class_ok and endpoint_ok and weak_ok
            if not status_ok:
                all_passed = False

            weak_str = f" | weak_rel={weak_rel_err:.2e}" if b >= 50.0 else ""
            print(
                f"b={b:5.1f} | ESCAPED  | alpha_cpp={alpha_cpp:.6f}, alpha_sci={alpha_scipy:.6f} | "
                f"|da|={alpha_diff:.2e} | max|H|={max_h:.2e}{weak_str} | {'PASS' if status_ok else 'FAIL'}"
            )

        results.append(
            {
                "b": b,
                "r_init": r_init,
                "traj": traj,
                "scipy_sol": sol,
                "expected_capture": expected_capture,
                "max_H": max_h,
                "alpha_cpp": alpha_cpp,
                "alpha_scipy": alpha_scipy,
                "alpha_diff": alpha_diff,
                "weak_rel_err": weak_rel_err,
            }
        )

    out_png = MEAS_DIR / "cpp_vs_scipy_validation.png"
    generate_validation_plot(results, out_png)
    print("-" * 96)
    print(f"Saved validation plot to: {out_png}")
    print(f"Overall validation status: {'PASS' if all_passed else 'FAIL'}")
    return 0 if all_passed else 1


if __name__ == "__main__":
    sys.exit(main())
