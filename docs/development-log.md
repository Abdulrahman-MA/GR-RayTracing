# Development Log

## Milestone 0: Initialization and Project Baseline

- Established Git repository linked with remote `https://github.com/Abdulrahman-MA/GR-RayTracing`.
- Initialized core repository specification and architectural guidelines.
- Configured modern C++20 CMake build system with strict warnings, optimization flags, and test target.
- Defined flat, zero-heap data models for spacetime coordinates, fixed-size matrices, and geodesic ray states.
- Implemented numerical solvers: fixed-step 4th-order Runge-Kutta (RK4) and adaptive Dormand-Prince 5(4).
- Implemented Schwarzschild and Kerr spacetimes with exact analytical metric derivatives.
- Formulated Hamiltonian geodesic equations with backward ray tracing support.
- Built virtual camera and local orthonormal tetrad frame transformation.
- Implemented multi-threaded scanline renderer producing binary P6 Netpbm images.
- Designed automated Catch2 test suite covering ODEs, metrics, geodesics, conservation laws, and ray classification.
- Implemented independent Python SciPy validation scripts for baseline checks and shadow analysis.

## Milestone 1: Symbolic General Relativity Engine & Derivation Notebook

- Implemented `tools/symbolic_gr.py` (`GREngine`), a SymPy symbolic tensor calculus engine computing metrics, fast block inverses, Christoffel symbols, Riemann/Ricci/Einstein tensors, and Kretschmann curvature invariants.
- Added `notebooks/01_symbolic_gr_metrics_and_derivations.ipynb` deriving Birkhoff's theorem, Schwarzschild $r = 2M$ vs. $r = 0$ singularities, Kerr horizons, ergosphere, and ZAMO frame-dragging.
- Symbolically verified analytical partial derivatives $\partial_\mu g^{\alpha\beta}$ against `SchwarzschildMetric.cpp` and `KerrMetric.cpp`.

## Milestone 2: 6-Layer Audit, EGM Review & Core Physics/Numerical Hardening

- Conducted a full 6-layer codebase audit and synthesized multi-reviewer EGM review (`docs/EGM_REVIEW_REPORT.md`, `docs/REFACTORING_AND_FEATURE_ROADMAP.md`).
- Unified the backward ray-tracing sign convention across `ObserverFrame` ($p^{(a)} = (+1, -\hat{n})$), `HamiltonianSystem`, `RayTracer`, and `docs/theory.md`.
- Hardened `Integrator` and `RayTracer` against IEEE-754 `NaN` step acceptance, `min_step_size` rejection stalls, horizon overshoot ($r \le r_+$), and polar coordinate singularities ($|\sin\theta| < 10^{-7}$).
- Fixed `AccretionDisk` physics with Bardeen–Press–Teukolsky `kerr_prograde_isco`, exact $u^t$ normalization, ZAMO-referenced Doppler shift $g$, and peak-normalized $g^4$ bolometric flux.
- Eliminated hot-path overhead by removing unused `MetricDerivatives::d_cov` and dead matrix/coordinate operators, adding `evaluate_covariant()` / `evaluate_inverse()`, skipping zero stationary-axisymmetric derivatives, and switching `Renderer` to lock-free `std::atomic<int>` row dispatch.
- Expanded Catch2 verification to 8 test suites (24 test cases / 725 assertions), including dedicated camera/tetrad and accretion-disk physics tests.

## Milestone 3: Tier 3 Visualization, Auto-Framing & Independent Scientific Validation

- Extended `Renderer` and `Camera` with asymptotic momentum-based celestial sky modes (`--bg flat|stars|grid`), ACES filmic tone-mapped blackbody disk shading in linear sRGB, and continuous $N \times N$ linear-space supersampling anti-aliasing (`--aa`).
- Added automatic disk camera framing in `main.cpp` (`--disk` without `--fov`), single-ray CSV trajectory export (`--export-ray`, `--ray-b`), and zero-dependency `tools/ppm_to_png.py`.
- Cross-validated C++ Schwarzschild geodesics against SciPy `DOP853` in `tools/validate_cpp_trajectories.py` (agreeing to $\max |\Delta\alpha| = 1.90 \times 10^{-10}\text{ rad}$ and generating `results/measurements/cpp_vs_scipy_validation.png`).
- Executed reproducible Kerr spin, inclination, and integrator-tolerance sweeps via `tools/run_kerr_sweep.py` (`results/measurements/kerr_sweep.csv`, `results/measurements/kerr_shadow_study.png`) and committed verified showcase renders under `results/images/`.
