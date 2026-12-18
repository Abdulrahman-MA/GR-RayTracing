# GR-RayTracing (`gr-raytracer`)

**C++20 · General Relativity · Adaptive RK45 · Zero-Dependency Core · Catch2 · Python/SymPy/SciPy**

A scientifically validated general-relativistic backward ray-tracing engine in C++20 for Schwarzschild and rotating Kerr black holes, paired with a symbolic SymPy tensor engine and independent SciPy `DOP853` cross-validation.

> **Research Question:** *How do black-hole spin and observer inclination affect the apparent shadow boundary, and how sensitive are the results to numerical integration accuracy?*

---

## Showcase Gallery

### Kerr Accretion Disk & Lensed Starfield (`a = 0.9M`, `--aa 2`)
Auto-framed Kerr spacetime with a geometrically thin relativistic accretion disk (exact ZAMO Doppler beaming, $g^4$ bolometric intensity, Bardeen–Press–Teukolsky ISCO, ACES filmic blackbody shading) and momentum-sampled lensed starfield:

![Kerr Accretion Disk and Lensed Starfield](results/images/kerr_disk_stars.png)

### Schwarzschild Gravitational Lensing & Einstein Rings (`--bg grid --aa 2`)
Asymptotic momentum-based celestial coordinate grid demonstrating primary and secondary lensed images around the Schwarzschild photon sphere:

![Schwarzschild Gravitational Lensing Grid](results/images/schwarzschild_grid.png)

### Shadow Asymmetry: Schwarzschild ($a=0$) vs. Kerr ($a=0.9M$)
Circular Schwarzschild shadow vs. frame-dragged, horizontally shifted, D-shaped Kerr shadow at $\theta_0 \approx 85^\circ$:

| Schwarzschild ($a = 0$) | Kerr ($a = 0.9M$) |
| :---: | :---: |
| ![Schwarzschild Shadow](results/images/schwarzschild_shadow.png) | ![Kerr Shadow](results/images/kerr_shadow.png) |

### Independent Numerical Validation & Kerr Parameter Study
Left: C++ adaptive Dormand–Prince 5(4) equatorial geodesics compared directly against SciPy's 8th-order `DOP853` ($\max |\Delta\alpha| = 1.90 \times 10^{-10}\text{ rad}$). Right: Quantitative Kerr spin, inclination, and integrator-tolerance sweeps:

| C++ vs. SciPy `DOP853` Cross-Validation | Kerr Spin, Inclination & Tolerance Study |
| :---: | :---: |
| ![C++ vs SciPy Validation](results/measurements/cpp_vs_scipy_validation.png) | ![Kerr Shadow Study](results/measurements/kerr_shadow_study.png) |

---

## Key Physics & Engineering Features

- **Spacetime Geometry (`SchwarzschildMetric`, `KerrMetric`)**:
  - Geometric units ($G = c = M = 1$), metric signature $(-, +, +, +)$.
  - Schwarzschild spherical coordinates and Kerr Boyer–Lindquist coordinates with analytical metric tensors, analytical inverses, and analytical inverse-metric derivatives $\partial_\mu g^{\alpha\beta}$.
  - Exact $a \to 0$ reduction from Kerr to Schwarzschild and `is_stationary_axisymmetric()` fast path skipping zero $\partial_t$ and $\partial_\phi$ derivatives.
- **Hamiltonian Null Geodesic Formulation**:
  - Integrates the 8-component covariant state $(t, r, \theta, \phi, p_t, p_r, p_\theta, p_\phi)$ with $H = \frac{1}{2}g^{\mu\nu}p_\mu p_\nu = 0$.
  - Unified backward ray-tracing convention preserving future-directed photon energy ($p_t < 0$) and angular momentum ($L_z = p_\phi$) while reversing affine evolution ($\lambda_{\text{back}} = -\lambda$).
- **ZAMO Orthonormal Tetrad (`ObserverFrame`)**:
  - Constructs the Zero-Angular-Momentum-Observer orthonormal tetrad at finite observer radius, maps inward camera look directions $\hat{n}$ to future-directed arriving photons $p^{(a)} = (+1, -\hat{n})$, and validates against singular positions.
- **Hardened Adaptive Dormand–Prince RK45 (`Integrator` & `RayTracer`)**:
  - Fixed-step RK4 and adaptive Dormand–Prince 5(4) with per-component `std::isfinite` checks, `min_step_size` failure trapping, horizon-overshoot step halving, polar singularity guard ($|\sin\theta| < 10^{-7} \to \text{NumericalFailure}$), and scale-aware Hamiltonian drift tracking.
  - Optional full-trajectory CSV export (`--export-ray`) for direct external solver comparison.
- **Thin Relativistic Accretion Disk (`AccretionDisk`)**:
  - Bardeen–Press–Teukolsky prograde ISCO inner radius `kerr_prograde_isco(M, a)`, exact Keplerian 4-velocity normalization $u^t$, ZAMO-referenced relativistic Doppler/gravitational shift $g$, and normalized $g^4$ bolometric intensity.
- **Rendering & Performance (`Renderer`, `Camera`, `Image`)**:
  - Zero-dependency C++20 core (stack-allocated fixed-size tensors, no heap allocation in inner integration loops).
  - Lock-free `std::atomic<int>` dynamic row dispatch across `std::thread::hardware_concurrency()`.
  - Automatic camera framing when `--disk` is enabled without `--fov`.
  - Asymptotic momentum-based lensed sky (`flat`, `stars`, `grid`), ACES filmic tone-mapped blackbody disk shading in linear sRGB, and continuous sub-pixel $N \times N$ linear-space anti-aliasing (`--aa`).
- **Symbolic Verification (`tools/symbolic_gr.py`)**:
  - SymPy `GREngine` symbolically derives Christoffel, Riemann, Ricci, Einstein, and Kretschmann invariants and verifies the analytical C++ metric and inverse-derivative formulas.

---

## Repository Structure

```text
GR-RayTracing/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── configs/
│   ├── kerr.json
│   └── schwarzschild.json
├── include/grrt/
│   ├── camera/          # Camera.hpp, ObserverFrame.hpp
│   ├── geodesics/       # GeodesicState.hpp, HamiltonianSystem.hpp, Integrator.hpp
│   ├── math/            # Coordinates.hpp, Matrix4.hpp, State.hpp
│   ├── metrics/         # Metric.hpp, SchwarzschildMetric.hpp, KerrMetric.hpp
│   ├── objects/         # AccretionDisk.hpp
│   ├── raytracing/      # RayOutcome.hpp, RayTracer.hpp
│   └── rendering/       # Image.hpp, Renderer.hpp
├── src/
│   ├── camera/          # Camera.cpp, ObserverFrame.cpp
│   ├── geodesics/       # HamiltonianSystem.cpp
│   ├── metrics/         # SchwarzschildMetric.cpp, KerrMetric.cpp
│   ├── raytracing/      # RayTracer.cpp
│   ├── rendering/       # Image.cpp, Renderer.cpp
│   └── main.cpp         # CLI entrypoint
├── tests/               # 8 Catch2 test files (24 test cases, 725 assertions)
├── tools/               # Symbolic GR, SciPy cross-validation, sweeps, shadow analysis, PPM->PNG
├── notebooks/
│   └── 01_symbolic_gr_metrics_and_derivations.ipynb
├── docs/                # Theory, architecture, validation, limitations, logs, EGM review
└── results/
    ├── images/          # Committed PNG renders
    ├── measurements/    # Validation & parameter-sweep plots
    └── trajectories/    # Trajectory export directory
```

---

## Build & Test Instructions

### Prerequisites
- C++20 compiler (`g++` / MinGW-W64, Clang, or MSVC)
- CMake $\ge 3.20$ (with Ninja or Visual Studio generator)
- Catch2 v3.5.2 (fetched automatically via CMake `FetchContent`, or offline via `-DFETCHCONTENT_SOURCE_DIR_CATCH2=...`)
- Python 3 with `numpy`, `scipy`, `matplotlib`, and `sympy` (for validation, plotting, and symbolic derivations)

### Using CMake Presets (MinGW + Ninja)

```bash
# Configure, build, and test Debug preset
cmake --preset mingw-debug
cmake --build --preset mingw-debug
ctest --preset mingw-debug

# Configure, build, and test Release preset
cmake --preset mingw-release
cmake --build --preset mingw-release
ctest --preset mingw-release
```

### Standard CMake Commands

```bash
# Single-config generator (Ninja / Make)
cmake -S . -B build-mingw-release -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release
cmake --build build-mingw-release
ctest --test-dir build-mingw-release --output-on-failure

# Multi-config generator (Visual Studio / MSVC)
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The Catch2 suite (`grrt_tests`) passes **24 test cases / 725 assertions** covering RK4/DP54 convergence, metric symmetry/inverses/derivatives, Kerr $a=0$ reduction, Hamiltonian & $p_t, p_\phi$ conservation, ZAMO tetrad orthonormality, accretion disk physics, and ray outcome classification.

---

## CLI Usage & Examples

### Options (`gr_raytracer`)

| Flag | Default | Description |
| :--- | :--- | :--- |
| `[schwarzschild\|kerr]` | `schwarzschild` | Optional positional spacetime mode |
| `--metric <schwarzschild\|kerr>` | `schwarzschild` | Spacetime metric |
| `--spin <a>` | `0.9` (for `kerr`) | Kerr dimensionless spin $a/M$ ($|a| \le M$) |
| `--r <r_obs>` | `40.0` | Observer Boyer–Lindquist radius ($r_{\text{obs}} > r_+$) |
| `--inclination <rad>` | `1.48` | Observer polar angle $\theta_0$ in radians |
| `--fov <rad>` | `0.35` | Vertical field of view in radians, $(0, \pi)$ |
| `--width <w>` | `256` | Image width in pixels |
| `--height <h>` | `256` | Image height in pixels |
| `--tol <tol>` | `1e-7` | Adaptive DP54 `abs_tol` and `rel_tol` |
| `--disk` | off | Enable geometrically thin equatorial accretion disk |
| `--r-in <val>` | Kerr prograde ISCO | Disk inner radius |
| `--r-out <val>` | `20.0` | Disk outer radius (must exceed `r_in`) |
| `--bg <flat\|stars\|grid>` | `flat` | Celestial sky background mode |
| `--aa <N>` | `1` | Linear-space $N \times N$ supersampling anti-aliasing (`1..8`) |
| `--out <filepath>` | `results/images/<metric>_shadow.ppm` | Output binary `P6` PPM image path |
| `--export-ray <csv_path>` | — | Export a single forward equatorial ray trajectory CSV |
| `--ray-b <b>` | `10.0` | Impact parameter $b = L_z / E$ for `--export-ray` |
| `-h, --help` | — | Show CLI help |

> **Automatic Disk Framing:** When `--disk` is enabled and `--fov` is not explicitly set, `gr_raytracer` ensures $r_{\text{obs}} \ge 2.5\,r_{\text{out}}$ (if `--r` was omitted) and automatically computes `fov = clamp(2 * atan(1.15 * r_out / sqrt(max(1.0, r_obs^2 - r_out^2))), 0.2, 2.2)`.

### Example Commands

```bash
# 1. Schwarzschild shadow (flat background for quantitative analysis)
./build-mingw-release/gr_raytracer --metric schwarzschild --width 512 --height 512 --out results/images/schwarzschild_shadow.ppm

# 2. Kerr shadow (a = 0.9M, near-equatorial view)
./build-mingw-release/gr_raytracer --metric kerr --spin 0.9 --inclination 1.48353 --width 512 --height 512 --out results/images/kerr_shadow.ppm

# 3. Auto-framed Kerr accretion disk with lensed starfield & 2x2 AA
./build-mingw-release/gr_raytracer --metric kerr --spin 0.9 --inclination 1.35 --disk --bg stars --aa 2 --width 800 --height 600 --out results/images/kerr_disk_stars.ppm

# 4. Schwarzschild gravitational lensing coordinate grid
./build-mingw-release/gr_raytracer --metric schwarzschild --r 25 --fov 0.7 --bg grid --aa 2 --width 640 --height 480 --out results/images/schwarzschild_grid.ppm

# 5. Export a single forward equatorial geodesic trajectory to CSV
./build-mingw-release/gr_raytracer --metric schwarzschild --r 40 --tol 1e-10 --ray-b 6.0 --export-ray results/trajectories/schwarzschild_b6.0.csv
```

---

## Python Validation & Analysis Scripts

| Script / Notebook | Purpose |
| :--- | :--- |
| [`tools/symbolic_gr.py`](tools/symbolic_gr.py) | SymPy `GREngine` computing Christoffel, Riemann, Ricci, Einstein, Kretschmann invariants, and verifying C++ analytical derivatives |
| [`notebooks/01_symbolic_gr_metrics_and_derivations.ipynb`](notebooks/01_symbolic_gr_metrics_and_derivations.ipynb) | Interactive derivation of Birkhoff's theorem, Schwarzschild & Kerr geometries, and C++ formula checks |
| [`tools/validate_cpp_trajectories.py`](tools/validate_cpp_trajectories.py) | Cross-validates `gr_raytracer --export-ray` against an independent 4D SciPy `DOP853` solver across $b \in \{4.5, 6, 10, 50, 100\}M$ and generates `results/measurements/cpp_vs_scipy_validation.png` |
| [`tools/run_kerr_sweep.py`](tools/run_kerr_sweep.py) | Drives systematic Kerr spin, inclination, and integrator tolerance sweeps (`results/measurements/kerr_sweep.csv` and `results/measurements/kerr_shadow_study.png`) |
| [`tools/analyze_shadow.py`](tools/analyze_shadow.py) | Extracts shadow boundary pixels, area-equivalent radius $R_A$, fitted circle center offset $(\Delta x, \Delta y)$, and circularity residual $\sigma_R$ |
| [`tools/ppm_to_png.py`](tools/ppm_to_png.py) | Zero-dependency Python stdlib (`zlib`/`struct`) binary `P6` PPM-to-PNG converter |
| [`tools/validate_ode.py`](tools/validate_ode.py) / [`tools/validate_schwarzschild.py`](tools/validate_schwarzschild.py) | Standalone SciPy ODE convergence and reduced-orbit light-deflection / $3\sqrt{3}M$ capture checks |

---

## Documentation Index

- [Theory & Mathematical Conventions](docs/theory.md) — Geometric units, metrics, Hamiltonian equations, backward tracing, ZAMO tetrad, and symbolic proofs
- [Software Architecture](docs/architecture.md) — Module contracts, zero-heap inner loops, rendering pipeline, and threading
- [Scientific Validation Protocol](docs/validation.md) — Verification checklist, C++-vs-SciPy trajectory metrics, and Kerr sweep tables
- [Physical & Numerical Limitations](docs/limitations.md) — Horizon/polar coordinate singularities, geometric-optics scope, and data-export scaling
- [Development Log](docs/development-log.md) — Milestone history from baseline engine to Tier 3 visualization and validation
- [EGM Review Report](docs/EGM_REVIEW_REPORT.md) — Synthesized multi-reviewer audit findings and architectural decisions
- [Refactoring & Feature Roadmap](docs/REFACTORING_AND_FEATURE_ROADMAP.md) — Post-audit staged execution plan

---

## License

This project is licensed under the MIT License — see the [LICENSE](LICENSE) file for details.
