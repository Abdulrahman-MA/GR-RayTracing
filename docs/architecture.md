# Software Architecture and System Design

## 1. Architectural Philosophy and Layering

The engine is engineered around modularity, strict separation of concerns, and zero dynamic memory allocation in numerical inner loops. Metrics provide geometry; `HamiltonianSystem` evaluates equations of motion; `Integrator` advances the state; `RayTracer` manages termination and invariants; `Camera` and `ObserverFrame` map pixels to local ZAMO rays; and `Renderer` shades outcomes into linear sRGB buffers.

```text
+-------------------------------------------------------------+
|                          main.cpp                           |
+-------------------------------------------------------------+
                              |
                              v
+------------------+  +------------------+  +-----------------+
|     Renderer     |->|      Camera      |->|  ObserverFrame  |
+------------------+  +------------------+  +-----------------+
        |                      |                     |
        v                      v                     v
+------------------+  +------------------+  +-----------------+
|    RayTracer     |->| GeodesicState    |->|  Coordinates    |
+------------------+  +------------------+  +-----------------+
        |                      |                     |
        v                      v                     v
+------------------+  +------------------+  +-----------------+
|    Integrator    |->| HamiltonianSystem|->|     Matrix4     |
+------------------+  +------------------+  +-----------------+
                               |
                               v
                      +------------------+
                      |   Metric Base    |
                      +------------------+
                        /              \
                       v                v
            +--------------------+    +------------+
            |SchwarzschildMetric |    | KerrMetric |
            +--------------------+    +------------+
```

## 2. Core Modules and Contracts

### 2.1 Math Layer (`grrt/math`)
- `Coordinates`: Plain 4-component spacetime coordinate struct $(t, r, \theta, \phi)$ backed by `std::array<double, 4>` with named accessors and debug `assert(index < 4)` bounds checks (no unused arithmetic operators).
- `Matrix4`: Minimal stack-allocated $4 \times 4$ double-precision tensor type providing `zero()`, element access `(row, col)`, `multiply` and `operator*` for matrix-matrix and matrix-4-vector products, plus `operator+` and `operator-`.
- `State<N>`: N-dimensional fixed-size state vector (`State2`, `State4`, `State8`) with `size()` and vector-space arithmetic for generic ODE integration.

### 2.2 Metrics Layer (`grrt/metrics`)
- `Metric`: Abstract base class declaring:
  - `evaluate(const Coordinates&)` returning `MetricSample` ($g_{\mu\nu}$, $g^{\mu\nu}$, and `MetricDerivatives` storing only `std::array<Matrix4, 4> d_inv` for $\partial_\lambda g^{\mu\nu}$ — dead `d_cov` storage was removed).
  - `evaluate_covariant(const Coordinates&)` and `evaluate_inverse(const Coordinates&)` lightweight single-matrix accessors used by `ObserverFrame`, `AccretionDisk`, `HamiltonianSystem::evaluate_hamiltonian`, and asymptotic sky computation without evaluating metric derivatives.
  - `is_stationary_axisymmetric()` allowing stationary axisymmetric metrics to skip zero $t$- and $\phi$-derivative contractions.
  - `horizon_radius()`, `mass()`, and `spin()`.
- `SchwarzschildMetric`: Exact analytical metric, inverse, and radial/polar inverse-metric derivatives in spherical coordinates, validating finite positive mass.
- `KerrMetric`: Exact Boyer–Lindquist formulation with analytical/sparse inverse-metric derivatives with respect to $r$ and $\theta$, validating $M > 0$ and $|a| \le M$. Reduces cleanly to Schwarzschild when spin $a = 0$.

### 2.3 Geodesics Layer (`grrt/geodesics`)
- `GeodesicState`: Stack-allocated 8-component state vector $(t, r, \theta, \phi, p_t, p_r, p_\theta, p_\phi)$ with `size()`, `is_finite()`, `position()`, `momentum()`, and vector-space operators.
- `HamiltonianSystem`: Evaluates $dx^\mu/d\lambda$ and $dp_\mu/d\lambda$ from the null Hamiltonian $H = \frac{1}{2}g^{\mu\nu}p_\mu p_\nu$, supporting configurable backward or forward integration and skipping $\mu \in \{0, 3\}$ momentum derivatives when `metric.is_stationary_axisymmetric()` holds.
- `Integrator`: Templated numerical solver providing fixed-step `rk4_step` and `adaptive_dormand_prince_step` (Dormand–Prince 5(4)), using `StateType::size()` and per-component `std::isfinite` validation on `y5`, `y4`, and error ratios so non-finite trial steps are rejected immediately rather than accepted.

### 2.4 Camera Layer (`grrt/camera`)
- `ObserverFrame`: Computes and caches the local Zero-Angular-Momentum-Observer (ZAMO) orthonormal tetrad $e_{(a)}^\mu$ and the 128-byte `covariant_` metric at the observer location. Enforces strict input validation (rejecting non-finite positions, singular spatial metric components, horizons, and coordinate poles) and constructs future-directed arriving photon 4-momenta $p^{(a)} = (+1, -\hat{n})$ before lowering indices with `covariant_`.
- `Camera`: Validates positive image dimensions and $0 < \text{fov\_radians} < \pi$; provides both `generate_ray(int, int)` (pixel center) and continuous `generate_ray(double, double)` for sub-pixel supersampling anti-aliasing.

### 2.5 Ray Tracing Layer (`grrt/raytracing`)
- `RayOutcome`: Strongly-typed enum (`Captured`, `Escaped`, `DiskIntersection`, `MaximumSteps`, `NumericalFailure`).
- `RayTracer`: Configurable via `RayTracerConfig` (`escape_radius`, `capture_margin`, `backward_integration`, `track_hamiltonian_drift`, `integrator_config`, `disk`). Integrates rays (with optional `std::vector<GeodesicState>* out_trajectory` recording for CSV export), computes exact ZAMO observer energy for disk Doppler shifts, traps `min_step_size` rejection stalls, halves steps that overshoot inside $r_{\text{horizon}}$, and guards against polar coordinate singularities ($|\sin\theta| < 10^{-7} \to \text{NumericalFailure}$).

### 2.6 Objects Layer (`grrt/objects`)
- `AccretionDisk`: Geometrically thin equatorial disk ($\theta = \pi/2$) featuring the exact Bardeen–Press–Teukolsky `kerr_prograde_isco(mass, spin)` helper, linear equatorial crossing interpolation, exact metric-evaluated Keplerian 4-velocity normalization $u^t$, ZAMO-referenced relativistic Doppler/gravitational frequency shift $g = E_{\text{obs}} / (-u^t(p_t + \Omega_K p_\phi))$, and peak-normalized Shakura–Sunyaev radial profile scaled by bolometric $g^4$.

### 2.7 Rendering Layer (`grrt/rendering`)
- `Image`: Contiguous RGB byte buffer writing binary `P6` Netpbm PPM files.
- `Renderer`:
  - Lock-free `std::atomic<int>` dynamic row dispatch across worker threads for balanced load on curved-spacetime pixels.
  - Accumulates per-thread `RenderStats` (`captured`, `escaped`, `disk_intersections`, `max_steps`, `numerical_failures`, `total_steps`, `max_hamiltonian_drift`) without mutex contention.
  - Supports `BackgroundMode::{Flat, Stars, Grid}` with asymptotic momentum-based sky direction reconstruction (`compute_asymptotic_sky_direction`), ACES filmic tone-mapped blackbody disk shading in linear sRGB, and continuous $N \times N$ linear-space supersampling anti-aliasing (`aa_samples`).

## 3. Performance Optimizations

1. **Zero-Heap Inner Loops**: Coordinates, 4x4 matrices, and 8-component geodesic states live on the stack; no heap allocation occurs during per-ray integration.
2. **Lightweight Metric Fast Paths**: `evaluate_covariant()` and `evaluate_inverse()` avoid derivative evaluations outside ODE stepping, `MetricDerivatives` omits unused covariant derivatives, and stationary axisymmetric metrics skip zero $t/\phi$ momentum derivatives.
3. **Analytical Derivatives**: Spacetime inverse-metric derivatives are computed analytically rather than via finite differences.
4. **Dynamic Atomic Threading**: `std::atomic<int>` row work-stealing keeps all CPU cores busy even when rays near the photon sphere require significantly more adaptive steps than background rays.
5. **Adaptive Integration**: Dormand–Prince 5(4) enlarges step sizes in weak-field regions while automatically refining near the photon sphere and horizon cutoff.
