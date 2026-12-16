# GR-RayTracing: Synthesized EGM Full Review Report

> **Reviewers (Gemini 4 Hydrogen High):** `egm-codebase`, `egm-design`, `egm-zoom-out`, `egm-readiness`
> **Coordinator (Gemini 4 Neon High):** Synthesized against the full codebase (`include/grrt/**`, `src/**`, `tests/**`, `tools/**`, `CMakeLists.txt`, `docs/**`) and [`docs/REFACTORING_AND_FEATURE_ROADMAP.md`](./REFACTORING_AND_FEATURE_ROADMAP.md).

---

## 1. Executive Verdict

- **Audit Accuracy:** All major Tier 1–3 bugs identified in our 6-layer audit were **independently verified** with exact file/line evidence.
- **Readiness Verdict (prior to locking specs):** **BLOCKED ON 6 SMALL SPEC/PHYSICS LOCKS** — now resolved below.
- **Biggest New Catch:** An even worse **Critical IEEE-754 `NaN` Acceptance → False `DiskIntersection` → C++ Undefined Behavior** chain in `Integrator.hpp:97` → `AccretionDisk.hpp:41,50` → `Renderer.cpp:35-36`.

---

## 2. Newly Discovered Critical & Major Bugs (Missed in Initial Audit)

| Severity | Location | Finding & Required Fix |
| :--- | :--- | :--- |
| **CRITICAL** | `Integrator.hpp:97` → `RayTracer.cpp:54` → `AccretionDisk.hpp:41,50` → `Renderer.cpp:35-36` | `if (ratio > max_err_ratio)` silently ignores `NaN` (`NaN > 0.0` is `false`), so `max_err_ratio` stays `0.0`, **`accepted` becomes `true`**, `dt` grows $5\times$, and `NaN` enters `next_state`. `AccretionDisk` then evaluates `th1*th2 > 0` (`false`) and `r_cross < r_in || r_cross > r_out` (`false`), returning a **false `DiskIntersection`** with `intensity = NaN`, causing **C++ UB** at `static_cast<uint8_t>(std::clamp(NaN, ...))`. **Fix:** Check `std::isfinite(y5[i]) && std::isfinite(y4[i])` inside `Integrator` per component and immediately return `accepted = false, error_ratio = NaN`. |
| **CRITICAL** | `ObserverFrame.cpp:14-21` + `KerrMetric.cpp:44,76-83` | At polar inclination $\theta = 0$ (part of `README.md` Step 4.4), $g_{\phi\phi} = 0$: `ObserverFrame` clamps to `1e-12` creating invalid `1e6` tetrad entries, while `KerrMetric` computes `0 * Inf = NaN` in `d_inv`. **Fix:** Reject singular observer positions (`std::invalid_argument`) and offset exact poles (e.g., $\theta = 10^{-3}$ rad) in sweeps. |
| **CRITICAL** | `RayTracer.cpp:33` | A large step overshooting inside $r \le r_+$ (or $r < 0$) can be misclassified as `Captured` instead of being shrunk/rejected, and intermediate RK stages with $r \le r_+$ produce inverted light cones / `NaN`. **Fix:** Reject any step whose stages or `y5` violate finiteness or cross $r \le r_+$, halving `dt` down to `capture_margin`. |
| **MAJOR (Spec)** | `docs/theory.md:74` | Contradicts line 66 ($p_t < 0$): line 74 wrote `p^{(a)} = (-1, n_1, n_2, n_3)` (past-directed). **Fix:** Update `theory.md:74` to `p^{(a)} = (+1, -n_1, -n_2, -n_3)`. |
| **MAJOR (Spec)** | `REFACTORING_AND_FEATURE_ROADMAP.md` §1.2 | Proposed finite-radius `E_obs = -p_t / alpha_obs` omits Kerr frame-dragging! Exact ZAMO energy is $E_{\text{obs}} = -(p_t + \omega_{\text{obs}} p_\phi)/\alpha_{\text{obs}}$ (identically `1.0` for `Camera` rays). |
| **MAJOR** | `tools/analyze_shadow.py:25-45` | (1) `diff_y[:, :-1] | diff_x[:-1, :]` drops row `H-1` / col `W-1` with a 0.5 px axis bias; (2) empty shadow mask silently returns `(0.0, 0.0)` with exit code `0`; (3) `gray < 10` breaks on dark starfields or faint disks (use `--bg flat` + `--aa 1` for quantitative sweeps). |
| **MAJOR** | `KerrMetric.cpp:7-10`, `SchwarzschildMetric.hpp:9`, `Camera.cpp:9-10`, `RayTracer.cpp:16-18` | Missing input validation on `mass > 0`, `|spin| <= mass`, `width/height > 0`, `0 < fov < pi`, and `initial_step_size > 0`. |
| **MINOR** | `Matrix4.hpp:106`, `ObserverFrame.cpp`, `tools/validate_schwarzschild.py:57` | Missing `#include <utility>` (`std::swap`) in `Matrix4.hpp` and `#include <algorithm>` (`std::max`) in `ObserverFrame.cpp`; `validate_schwarzschild.py` crashes with `TypeError` if `compute_deflection` returns `None`. |

---

## 3. Unanimous Architectural Decisions (Resolved by EGM)

1. **Unified Sign Convention — VERIFIED SOUND:**
   - Keep `ObserverFrame::local_to_coordinate_momentum(n1, n2, n3)` accepting unit inward look vector $\hat{n}$ and producing future-directed arriving photon $p^{(a)} = (+1, -\hat{n})$:
     - $p^t > 0$, $p_t = -\alpha + \omega\sqrt{g_{\phi\phi}} n_3 < 0$, $L_z = p_\phi = -\sqrt{g_{\phi\phi}} n_3$.
     - For Kerr $a > 0$, left screen ($u < 0 \implies L_z > 0$) is prograde (flattened D-edge, Doppler blueshifted $g > 1$); shadow shifts **right** ($u > 0$).
   - Keep `HamiltonianSystem(metric, true)` (`backward = true`) as the canonical ray tracer convention; expose `bool backward_integration{true}` on `RayTracerConfig` cleanly for forward unit tests (`test_ray_classification.cpp`) AND add a camera-generated backward test.
2. **Keep `virtual Metric` — Cut `std::variant` / Template Refactor:**
   - Both `egm-design` and `egm-zoom-out` agree: vtable dispatch is $<1\%$ overhead (~1–2 cycles).
   - Instead, fix the **real** hot-path bottlenecks:
     - Delete dead `MetricDerivatives::d_cov` (512 B/eval, never read anywhere in `src/` or `tests/`).
     - Add `evaluate_covariant(x)` (128 B) and `evaluate_inverse(x)` (128 B) on `Metric` so `ObserverFrame`, `AccretionDisk`, and `evaluate_hamiltonian` skip all derivative work.
     - Skip zero `d_inv[0]`/`d_inv[3]` in `HamiltonianSystem` (gated by `virtual bool is_stationary_axisymmetric() const noexcept`), and replace 4 dense $4\times 4$ matrix multiplies in `KerrMetric.cpp:76-83` with analytical/sparse `d_inv`.
     - Replace static strips in `Renderer.cpp` with `std::atomic<int> next_row{0}`.
3. **YAGNI Cuts & Deletions (`egm-zoom-out`):**
   - **Delete dead code:** `Matrix4::inverse()` (53 lines, never called), duplicate `Matrix4::multiply(Coordinates)`, unused `Coordinates` arithmetic operators (`+=, -=, *=, +, -, *`).
   - **Cut from Tier 2.3:** Do NOT add unused `operator/`, `constexpr inverse()`, or scalar `Matrix4` operators. Only add `size()` on `State<N>`/`GeodesicState` and `is_finite()` on `GeodesicState`.
   - **Defer FSAL & Complex Polar Reflection out of Tier 1:**
     - In Tier 1, use a clean `|sin(theta)| < 1e-7 -> NumericalFailure` guard (never naively reflect when $p_\phi \ne 0$, which is centrifugal-barrier overshoot!).
     - Add stateless FSAL (`const StateType* cached_k1 = nullptr` + `StepResult::next_k1`) in Tier 2 if desired, after eliminating the bigger `evaluate_hamiltonian` + `d_cov` waste.
   - **Cut C++ JSON Parser & `stb_image_write.h`:** Drive parameter sweeps from Python via simple CLI flags (including **`--tol`** for integrator accuracy sensitivity!) and convert PPM→PNG in Python (stdlib `zlib`+`struct` or `matplotlib`).
   - **Reset `docs/validation.md` & `README.md`:** Align docs honestly with the zero-dependency C++20 core (no Boost/Eigen/JSON).
4. **Tier 3 Sky Direction Fix (`egm-design`):**
   - When adding a celestial background in Tier 3, sample the sky using the escaping momentum direction ($-p^i \propto +\dot{x}_{\text{back}}^i$) instead of $(\theta_{\text{final}}, \phi_{\text{final}})$ at finite $R_{\text{esc}} = 80M$ (eliminates $\sim 3.6^\circ$ parallax distortion on Einstein rings).

---

## 4. Exact Windows Build & Test Strategy (`egm-readiness`)

- **Do NOT touch the stale MSVC `build/` directory** (it is locked to Visual Studio `cl.exe`, which isn't on standard PowerShell `PATH`).
- Use an isolated MinGW-W64 (`g++` 15.2.0 + `ninja`) build directory reusing the already-cloned Catch2 source offline:
  ```powershell
  cmake -S . -B build-mingw -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Debug -DFETCHCONTENT_SOURCE_DIR_CATCH2="$PWD/build/_deps/catch2-src"
  cmake --build build-mingw
  ctest --test-dir build-mingw --output-on-failure

  cmake -S . -B build-mingw-release -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_SOURCE_DIR_CATCH2="$PWD/build/_deps/catch2-src"
  cmake --build build-mingw-release
  ```
- Fix `CMakeLists.txt` lines 10 & 12 to apply `/O2` / `-O3` only on `Release` (`$<$<CONFIG:Release>:-O3>`).

---

## 5. Locked Step-by-Step Implementation Order (Slow & Incremental)

1. **Step 1 (Gate 1 — Core Physics & Green Build):**
   - Fix `CMakeLists.txt` build flags + confirm clean `build-mingw` build.
   - Fix unified sign convention (`ObserverFrame`, `RayTracer`, `docs/theory.md:74`).
   - Fix `Integrator.hpp` per-component `std::isfinite` check + `min_step_size` trap + `size()` + remove unused `c2..c5`.
   - Fix `RayTracer.cpp` horizon overshoot + polar guard + post-step checks + step counter.
   - Fix `tests/test_ode.cpp` & `tests/test_ray_classification.cpp` → **100% `ctest` pass + first real Schwarzschild & Kerr shadow renders!**
2. **Step 2 (Gate 2 — Lean Hot-Path, Cleanup & Verification Tests):**
   - Drop dead `d_cov` & dead `Matrix4`/`Coordinates` code; add `Metric::evaluate_covariant` / `evaluate_inverse`; shrink `ObserverFrame` to `Matrix4 covariant_`; skip zero `d_inv[0]/[3]`.
   - Dynamic `std::atomic<int> next_row{0}` in `Renderer.cpp` + `RenderStats` summary.
   - Add `test_camera_and_tetrad.cpp` + finite-difference derivative tests in `test_metrics.cpp`.
3. **Step 3 (Gate 3 — CLI, Cross-Solver Validation & Kerr Shadow Sweep):**
   - Add lean CLI flags (`--metric`, `--spin`, `--r`, `--inclination`, `--fov`, `--width`, `--height`, `--tol`, `--out`, `--export-ray`).
   - Fix `tools/analyze_shadow.py` (circle fit + non-empty check + edge bounds) + add `tools/validate_cpp_trajectories.py` (true C++ CSV vs. 4D SciPy comparison) + `tools/run_kerr_sweep.py` (spin, inclination, and `--tol` convergence plots + PNG export).
4. **Step 4 (Gate 4 — Relativistic Accretion Disk & Visual Polish):**
   - Fix `AccretionDisk.hpp` (exact $u^t$, ZAMO $E_{\text{obs}}$, Doppler sign, $g^4$, peak normalization, Bardeen–Press–Teukolsky `kerr_prograde_isco`, equatorial ray guard) + `test_accretion_disk.cpp`.
   - Optional visual modes: Doppler blackbody disk shading + tone mapping + momentum-based celestial starfield/Einstein-ring background (`--bg stars|grid|flat`).
