# GR-RayTracing: Refactoring & Feature Roadmap (Post-Audit Plan)

> **Context:** This roadmap consolidates all findings from our 6-layer file-by-file audit ([`docs/LEARNING_AND_AUDIT_LOG.md`](./LEARNING_AND_AUDIT_LOG.md)) into a staged execution plan. It is structured so an **EGM architectural & implementation-readiness review** can audit the plan against the codebase before we implement changes incrementally, one step at a time.

---

## 🎯 Guiding Principles

1. **Physics First, Features Second:** Do not add visual features until the core ray tracer passes analytical GR invariants ($\mathcal{H} = 0$, $p_t, p_\phi$ conservation, photon sphere $r_{\text{ph}} = 3M$, critical impact parameter $b_{\text{crit}} = 3\sqrt{3}M$, Kerr reduction $a \to 0$) and builds/passes Catch2 cleanly.
2. **One Unified Sign Convention:** Eliminate mixed forward/backward conventions across the camera, observer tetrad, Hamiltonian system, and tests.
3. **Incremental Ownership:** Implement and verify each item step-by-step with tests and visual/numerical outputs before moving to the next.

---

## 🔴 Tier 1 — Critical Physics & Numerical Bug Fixes (Core Correctness)

*Goal: Fix broken physics, numerical traps, and guaranteed test failures so the engine compiles cleanly, passes 100% of unit tests, and renders physically accurate Schwarzschild & Kerr shadows + accretion disks.*

### 1.1 Unify the Backward Ray-Tracing Sign Convention
- **Current Bug (Double Negation):**
  - `Camera::generate_ray` emits an inward spatial look vector $\hat{n}$ (`dir1 = -1.0`, so $n_1 < 0$).
  - `ObserverFrame::local_to_coordinate_momentum` sets `p0 = -1.0` (confusing covariant $p_{(0)} = -1$ with contravariant $p^{(0)} = +1$), yielding $p_t > 0$ (past-directed) and $p_r < 0$.
  - `RayTracer::trace_ray` hardcodes `HamiltonianSystem(metric, true)` (`backward_ = true`, multiplying both $\dot{x}^\mu$ and $\dot{p}_\mu$ by `-1.0`).
  - Result: $\frac{dr}{d\lambda_{\text{back}}} = (-1) \cdot g^{rr} p_r > 0$, so **every camera ray flies outward away from the black hole**, `test_ray_classification.cpp` fails on capture, and Kerr frame-dragging / disk Doppler signs are inverted.
- **Target Files:**
  - [`include/grrt/camera/ObserverFrame.hpp`](../include/grrt/camera/ObserverFrame.hpp), [`src/camera/ObserverFrame.cpp`](../src/camera/ObserverFrame.cpp)
  - [`src/camera/Camera.cpp`](../src/camera/Camera.cpp)
  - [`include/grrt/raytracing/RayTracer.hpp`](../include/grrt/raytracing/RayTracer.hpp), [`src/raytracing/RayTracer.cpp`](../src/raytracing/RayTracer.cpp)
  - [`tests/test_ray_classification.cpp`](../tests/test_ray_classification.cpp)
- **Planned Fix:**
  1. Adopt **one canonical physical photon convention** matching [`docs/theory.md`](./theory.md):
     - A photon arriving *at* the observer from viewing direction $\hat{n}$ has future-directed local 4-momentum $p^{(a)} = (+1, -\hat{n})$ (propagating from the scene into the camera, so $p_t = -E < 0$ and $p^r > 0$ when looking inward).
     - `ObserverFrame::local_to_coordinate_momentum(n1, n2, n3)` (or a clearly named `look_direction_to_incoming_momentum`) constructs $p^\mu = (+1) e_{(0)}^\mu - n_1 e_{(1)}^\mu - n_2 e_{(2)}^\mu - n_3 e_{(3)}^\mu$, keeping `Camera::generate_ray` passing the intuitive look vector $\hat{n}$.
     - `HamiltonianSystem(metric, true)` (`backward = true`) integrates backward in time ($\lambda_{\text{back}} = -\lambda$), flipping $\dot{x}^\mu = -g^{\mu\nu}p_\nu$ so rays march inward ($\dot{r} < 0$) while preserving the true physical signs of $E = -p_t > 0$ and $L_z = p_\phi$ for Kerr asymmetry and disk Doppler beaming.
  2. Expose `bool backward_integration{true};` in `RayTracerConfig` so forward-launched test rays can explicitly trace forward (`backward = false`), OR construct test rays consistently with `backward = true` (prefer supporting `backward_integration` in `RayTracerConfig` AND testing camera-generated capture/escape).
  3. Add `#include <algorithm>` in `ObserverFrame.cpp`, normalize/guard `(n1, n2, n3)`, and validate non-singular metric components at `observer_pos` (avoiding silent `1e-12` clamping inside the horizon).

### 1.2 Fix Relativistic Accretion Disk Physics & Brightness
- **Current Bugs in [`include/grrt/objects/AccretionDisk.hpp`](../include/grrt/objects/AccretionDisk.hpp):**
  1. Missing 4-velocity time normalization $u^t$ (hardcoded `u_t = -1.0`), erasing gravitational redshift and time dilation ($4\times$ flux error at Schwarzschild ISCO).
  2. Inverted Doppler sign (`pt * (-1.0) + pphi * omega_k` computes $E + \Omega_K L_z$ instead of $-p_\mu u^\mu = u^t(E - \Omega_K L_z)$), brightening the receding side instead of the approaching side.
  3. Uses monochromatic $g^3$ instead of bolometric $g^4$ (`std::pow(g, 4.0)`) on the frequency-integrated Shakura–Sunyaev flux profile.
  4. Unnormalized `base_intensity = (r_in/r)^3 (1 - sqrt(r_in/r))` has a global maximum of $\frac{6^6}{7^7} \approx 0.05665$, producing a nearly black render ($\le 14/255$).
  5. Hardcoded `r_in = 6.0` ignores Kerr spin dependence of the prograde ISCO.
- **Target Files:**
  - [`include/grrt/objects/AccretionDisk.hpp`](../include/grrt/objects/AccretionDisk.hpp)
  - [`src/raytracing/RayTracer.cpp`](../src/raytracing/RayTracer.cpp)
- **Planned Fix:**
  1. Pass the `Metric&` (or evaluate $g_{tt}, g_{t\phi}, g_{\phi\phi}$ at $(r_{\text{cross}}, \pi/2)$) inside `check_crossing` to compute exact 4-velocity normalization:
     $$u^t = \frac{1}{\sqrt{-g_{tt} - 2g_{t\phi}\Omega_K - g_{\phi\phi}\Omega_K^2}}$$
     (validating the radical $> 0$ inside the photon orbit).
  2. Compute exact frequency shift $g = \frac{E_{\text{obs}}}{-u^t(p_t + \Omega_K p_\phi)}$ (where $E_{\text{obs}} = -p_{t,\text{obs}} / \alpha_{\text{obs}}$ or normalized to $1$ at infinity; specifically if observer is at finite $r_{\text{obs}}$, account for $p_\mu u^\mu_{\text{obs}}$ vs asymptotic $E = -p_t$).
  3. Update bolometric flux to $I_{\text{obs}} = \hat{F}(r_{\text{cross}}) \cdot g^4$, normalized by dividing $(r_{\text{in}}/r)^3(1 - \sqrt{r_{\text{in}}/r})$ by $\frac{6^6}{7^7}$.
  4. Add static helper `AccretionDisk::kerr_prograde_isco(double mass, double spin)` using the exact Bardeen–Press–Teukolsky formula.
  5. Guard equatorial start edge case (`th1 == 0.0` at step 0) and remove unused `<array>` include.

### 1.3 Fix Integrator & RayTracer Numerical Traps
- **Target Files:**
  - [`include/grrt/geodesics/Integrator.hpp`](../include/grrt/geodesics/Integrator.hpp)
  - [`src/raytracing/RayTracer.cpp`](../src/raytracing/RayTracer.cpp)
- **Planned Fix:**
  1. **Fix `min_step_size` Infinite Reject Loop & Hidden `NaN` Trap:**
     - In `RayTracer::trace_ray`, immediately check `if (!std::isfinite(step_res.error_ratio))` $\to$ return `RayOutcome::NumericalFailure`.
     - If `!step_res.accepted && dt <= config_.integrator_config.min_step_size` $\to$ break/return `RayOutcome::NumericalFailure` instead of repeating the identical rejected trial step 10,000 times.
  2. **Implement FSAL (First-Same-As-Last) in Dormand–Prince 5(4):**
     - Reuse `k7 = f(y5)` from an accepted step as `k1` of the next step (eliminates 1 out of 7 derivative evaluations = ~14.3% speedup with identical mathematical output).
  3. **Add Polar Axis Guard ($\theta \to 0$ or $\theta \to \pi$):**
     - Guard against $1/\sin^2\theta$ blow-ups near the poles (e.g., reflect $(\theta, \phi)$ smoothly across the pole if $\theta < 0$ or $\theta > \pi$, or clamp/abort cleanly if $\sin\theta < 10^{-7}$).
  4. **Validate Post-Step Boundaries Before Hamiltonian Check:**
     - Check finiteness and $r \le r_{\text{capture}}$ before calling `evaluate_hamiltonian(current_state)`.
  5. **Remove Dead Variables & Fix Step Counter:**
     - Remove unused `c2..c5` in `Integrator.hpp`; replace `sizeof(StateType)/sizeof(double)` with `StateType::size()` (or a concept/trait fallback); increment `result.steps` only when a step attempt actually runs (and track accepted vs. rejected steps cleanly if helpful).

### 1.4 Fix Broken Unit Tests & Build Hygiene
- **Target Files:**
  - [`tests/test_ode.cpp`](../tests/test_ode.cpp)
  - [`tests/test_ray_classification.cpp`](../tests/test_ray_classification.cpp)
  - [`CMakeLists.txt`](../CMakeLists.txt)
- **Planned Fix:**
  1. Fix `tests/test_ode.cpp` RK4 loop so the final step clamps to `t_final - t` (just like the DP54 test below it), instead of overshooting $2\pi$ to $t = 6.29$.
  2. Update `tests/test_ray_classification.cpp` to match the unified sign convention and assert Hamiltonian drift $|\mathcal{H}| < 10^{-6}$.
  3. Use generator expressions in `CMakeLists.txt` (`$<$<CONFIG:Release>:-O3>` / `$<$<CONFIG:Release>:/O2>`) so `Debug` presets remain debuggable.
  4. Verify clean CMake build + `ctest` execution (resolving the Windows/MinGW FetchContent Catch2 setup cleanly).

---

## 🟡 Tier 2 — Engineering, Performance & Test Coverage Upgrades

*Goal: Eliminate AI-generated code duplication, remove virtual/redundant hot-path overhead, and establish real unit test coverage across every layer.*

### 2.1 Multi-Threading Load Balancing (`Renderer.cpp`)
- **Current Flaw:** Static horizontal strips `[y_start, y_end)` cause severe thread starvation because center rows (near the photon sphere) take $10\times$–$50\times$ longer than top/bottom sky rows.
- **Planned Fix:** Replace static row chunks with a lock-free `std::atomic<int> next_row{0}` dynamic row dispatcher in [`src/rendering/Renderer.cpp`](../src/rendering/Renderer.cpp) and add a `RenderStats` summary struct (counts per `RayOutcome`, total steps, `max_hamiltonian_drift`, render duration).

### 2.2 Hot-Path Performance Optimizations
- **Target Files:** [`Metric.hpp`](../include/grrt/metrics/Metric.hpp), [`SchwarzschildMetric.cpp`](../src/metrics/SchwarzschildMetric.cpp), [`KerrMetric.cpp`](../src/metrics/KerrMetric.cpp), [`HamiltonianSystem.cpp`](../src/geodesics/HamiltonianSystem.cpp)
- **Planned Fix:**
  1. Add `virtual Matrix4 evaluate_inverse(const Coordinates& x) const = 0;` on `Metric` so `HamiltonianSystem::evaluate_hamiltonian` does not compute 8 discarded derivative matrices on every step (and optionally allow disabling per-step drift checks during production renders via `RayTracerConfig::track_hamiltonian_drift`).
  2. In `HamiltonianSystem::evaluate_derivatives`, skip $\mu \in \{0, 3\}$ derivative sums when stationary/axisymmetric (or skip zero matrices) and factor out `-0.5` outside the inner $(\alpha,\beta)$ loop while exploiting matrix symmetry.
  3. *(Optional architecture decision for EGM review)* Evaluate whether to keep runtime `Metric` polymorphism vs. `std::variant` / templates to eliminate vtable calls inside the ODE loop.

### 2.3 Clean Up Math Primitives & Deduplication
- **Target Files:** [`Coordinates.hpp`](../include/grrt/math/Coordinates.hpp), [`Matrix4.hpp`](../include/grrt/math/Matrix4.hpp), [`State.hpp`](../include/grrt/math/State.hpp), [`GeodesicState.hpp`](../include/grrt/geodesics/GeodesicState.hpp), [`ObserverFrame.hpp`](../include/grrt/camera/ObserverFrame.hpp), [`Image.cpp`](../src/rendering/Image.cpp)
- **Planned Fix:**
  1. Add `size()`, `is_finite()`, `operator/`, `operator/=`, `operator==`, and debug `assert` bounds checks across vector/matrix primitives.
  2. Unify `Matrix4::multiply` via a single template for any 4-component vector type (`Coordinates`, `std::array<double, 4>`, `State<4>`), and add `operator*(Matrix4, std::array<double, 4>)` + scalar `*` / `/` for `Matrix4` + `constexpr` on `Matrix4::inverse()`.
  3. Deduplicate `GeodesicState` / `State<8>` arithmetic operators and shrink `ObserverFrame`'s stored `MetricSample` (1,280 B) down to `Matrix4 covariant_` (128 B).
  4. Replace hardcoded `1.5707963267948966` literals with `std::numbers::pi * 0.5` (`<numbers>`).
  5. Guard `Image(width, height)` against negative/zero/overflowing dimensions.

### 2.4 Expand Automated Test Coverage
- **New / Updated Tests:**
  - `tests/test_metrics.cpp`: Add numerical finite-difference verification of `d_cov` and `d_inv` for both Schwarzschild and Kerr.
  - `tests/test_camera_and_tetrad.cpp` *(New)*: Verify ZAMO tetrad orthonormality ($g_{\mu\nu} e_{(a)}^\mu e_{(b)}^\nu = \eta_{ab}$), initial null condition $\mathcal{H} = 0$ across all screen quadrants, inward radial velocity under backward integration, and Kerr horizontal shadow shift.
  - `tests/test_accretion_disk.cpp` *(New)*: Verify `kerr_prograde_isco`, equatorial crossing interpolation, $u^t$ normalization at ISCO ($u^t = \sqrt{2}$ at $r=6M$ Schwarzschild), approaching blueshift ($g > 1$) vs. receding redshift ($g < 1$), and $g^4$ flux scaling.

---

## 🟢 Tier 3 — Signature Features & Scientific Deliverables

*Goal: Turn the fixed engine into a complete, reproducible computational-physics project answering the core research question (`README.md`) with rich visualizations and cross-solver validation.*

### 3.1 Full CLI Configuration, Anti-Aliasing & Diagnostics (`src/main.cpp` + `Camera`)
- Add subpixel floating-point `Camera::generate_ray(double px, double py)` and multi-sample anti-aliasing (`--aa N` stratified/grid supersampling).
- Add clean CLI flags in `src/main.cpp` (`--metric`, `--spin`, `--r`, `--inclination`, `--fov`, `--width`, `--height`, `--disk`, `--r-in`, `--r-out`, `--aa`, `--bg`, `--out`, `--export-ray`) plus printed `RenderStats` (outcome counts, timing, max Hamiltonian drift).
- Optionally support lightweight JSON config or update [`docs/validation.md`](./validation.md) to reflect exact implemented capabilities honestly.

### 3.2 Gravitationally Lensed Celestial Background & Relativistic Disk Shading
- **Escaped-Ray Celestial Sky Mapping (`Renderer.cpp`):** Instead of flat navy blue `(25, 35, 65)`, map escaped ray direction $(\theta_{\text{final}}, \phi_{\text{final}})$ (or momentum direction at $R_{\text{esc}}$) to a procedural starfield + subtle celestial coordinate grid, visibly revealing **Einstein rings** and secondary lensed images around the black hole!
- **Relativistic Disk Color Map & Tone Mapping:** Map Doppler-shifted factor $g$ and radial disk temperature $T(r) \propto (r_{\text{in}}/r)^{3/4}(1 - \sqrt{r_{\text{in}}/r})^{1/4}$ to physically motivated warm-orange $\to$ blue-white colors, followed by **Reinhard tone mapping** ($C / (1 + C)$) and **sRGB gamma encoding** ($\gamma = 2.2$).
- **PNG Export Helper:** Either integrate single-header `stb_image_write.h` or add a clean Python `tools/ppm_to_png.py` converter so renders display directly in `README.md` and reports.

### 3.3 Real C++-vs-SciPy Cross-Validation & Kerr Parameter Sweep
- **Trajectory Export Mode:** Add optional `std::vector<GeodesicState>* out_trajectory` to `RayTracer::trace_ray` and write CSV/JSON ray paths into `results/trajectories/`.
- **True Cross-Solver Validation (`tools/validate_cpp_trajectories.py`):** Compare actual C++ DP54 photon trajectories and deflection angles directly against independent SciPy `solve_ivp` trajectories (plotting residuals).
- **Automated Kerr Spin & Inclination Study (`tools/run_kerr_sweep.py`):**
  - Sweep spin $a \in \{0.0, 0.3, 0.6, 0.9, 0.98\}M$ and inclination $\theta_0 \in \{15^\circ, 45^\circ, 85^\circ\}$, measure area-equivalent radius $R_A$ and circularity residual $\sigma_R$ via an improved `tools/analyze_shadow.py` (with algebraic/least-squares circle fitting), and output results to `results/measurements/`.
  - Directly answers the core research question stated in [`README.md`](../README.md): *"How do black-hole spin and observer inclination affect the apparent shadow boundary, and how sensitive are the results to numerical integration accuracy?"*

---

## 🔍 Pre-Implementation Checklist for EGM Review
- [ ] **Architecture (`egm-design`):** Confirm the unified sign convention ($p^{(a)} = (+1, -\hat{n})$ + `backward = true`) and whether to retain `virtual Metric` or switch to static dispatch (`std::variant`/templates).
- [ ] **Codebase Fidelity (`egm-codebase-details`):** Cross-check every file path, formula, and bug cited in Tiers 1–3 against the actual C++ source.
- [ ] **Simplicity & Scope (`egm-zoom-out`):** Flag any over-engineered Tier 2/3 items (YAGNI) that can be simplified.
- [ ] **Actionability (`egm-implementation-readiness`):** Verify each Tier 1–3 task has unambiguous interfaces, formulas, and test acceptance criteria before coding begins.
