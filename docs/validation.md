# Scientific Validation Protocol

## 1. Validation Checklist

| Verification Standard | Metric / Target | Status |
| :--- | :--- | :--- |
| 1. ODE Convergence | RK4 achieves 4th-order $O(h^4)$ slope on harmonic oscillator | Verified |
| 2. Weak-Field Deflection | Schwarzschild light bending approaches $4M/b$ for $b \gg M$ | Verified (SciPy reference); C++ cross-solver Pending |
| 3. Critical Capture Threshold | Photon capture boundary asymptotically approaches $b_{\text{crit}} = 3\sqrt{3}M \approx 5.196M$ | Verified (bracketed in SciPy & C++ tests) |
| 4. Kerr Metric Reduction | Kerr metric tensor and inverse match Schwarzschild when spin $a = 0$ | Verified |
| 5. Conservation Laws | Null constraint $|H| < 10^{-6}$ and conserved $p_t, p_\phi$ preserved | Verified |
| 6. Shadow Resolution Convergence | Boundary extraction remains stable under resolution and tolerance tightening | Pending (CLI `--tol`/`--width`/`--height` ready; sweep Pending) |
| 7. Reproducible Parameter Sweeps | CLI-driven reproducible parameter runs (`--metric`, `--spin`, `--r`, `--inclination`, `--fov`, `--width`, `--height`, `--tol`, `--disk`, `--out`) | Implemented (sweep Pending) |
| 8. Failure Segregation | Numerical divergence and step budget exhaustion segregated from physical capture | Verified |

## 2. Independent Reference Solvers

Standalone Python SciPy reference solvers (`tools/validate_ode.py` and `tools/validate_schwarzschild.py`) run adaptive Runge-Kutta 4(5) with explicit zero-crossing event detection to verify:
1. Exact harmonic oscillator trajectories.
2. Asymptotic deflection angles across sweeps of impact parameters $b \in [50, 200] M$.
3. Analytical capture threshold bracketed around $b_{\text{crit}} = 3\sqrt{3} M$.

The C++20 ray-tracing core is zero-dependency (requiring only the C++20 standard library, plus Catch2 for unit tests); automated C++ trajectory export cross-validation against a 4D SciPy geodesic solver remains pending.

## 3. Quantitative Shadow Measurements

Following Cunha and Herdeiro (2018), `tools/analyze_shadow.py` extracts the shadow boundary via 4-neighbor masking across the full $(H, W)$ image and measures:
1. **Area-Equivalent Radius**:
   $$R_A = \sqrt{\frac{A}{\pi}}$$
   where $A$ is the enclosed shadow area in the image plane.
2. **Algebraic Least-Squares Circle Fit & Circularity Residual**:
   Fit $x^2 + y^2 = 2 c_x x + 2 c_y y + c_0$ to the detected boundary pixel centers $(x_k, y_k)$ for $(c_x, c_y, R_0)$, report centroid offset $(c_x - W/2, c_y - H/2)$, and calculate the root-mean-square residual:
   $$\sigma_R = \frac{1}{R_0} \sqrt{\frac{1}{N} \sum_{k=1}^N (r_k - R_0)^2}$$
   For Schwarzschild, $\sigma_R \approx 0$ and the centroid offset is $\approx (0, 0)$ due to spherical symmetry. For Kerr at non-zero inclination, $\sigma_R > 0$ and a horizontal centroid shift quantify the characteristic asymmetry resulting from frame-dragging.
