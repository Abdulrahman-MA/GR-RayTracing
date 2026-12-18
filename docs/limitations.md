# Physical and Numerical Limitations

## 1. Coordinate Singularities

The engine utilizes standard Schwarzschild coordinates $(t, r, \theta, \phi)$ for static black holes and Boyer-Lindquist coordinates for rotating Kerr black holes.

Both coordinate systems possess coordinate singularities at their respective event horizons:
- Schwarzschild: $r = 2M$
- Kerr: $r = r_+ = M + \sqrt{M^2 - a^2}$

To prevent numerical divergence caused by coordinate singularities, rays are evaluated against a capture cutoff boundary:
$$r_{\text{cutoff}} = r_+ + \epsilon$$
Rays penetrating this boundary are classified as captured, and trial steps that overshoot inside $r \le r_+$ are rejected and halved so the solver never evaluates interior horizon states. Future versions may adopt horizon-penetrating coordinates (e.g. Kerr-Schild coordinates) to trace trajectories through horizons.

## 2. Polar Singularities

In spherical and Boyer-Lindquist coordinates, the coordinate transformation becomes degenerate at the poles $\theta = 0$ and $\theta = \pi$ where $\sin\theta \to 0$ and $g^{\phi\phi} \propto 1/\sin^2\theta$ diverges.

To ensure numerical safety without silently corrupting trajectories:
- `ObserverFrame` rejects singular observer positions (including exact coordinate poles where $g_{\phi\phi} \le 10^{-12}$), requiring cameras to be placed at non-zero inclinations away from exact poles (e.g. $\theta \ge 10^{-3}\text{ rad}$ for near-polar sweeps).
- `RayTracer::trace_ray` enforces an explicit polar guard during integration: any ray reaching $|\sin\theta| < 10^{-7}$ immediately terminates as `RayOutcome::NumericalFailure` rather than naively reflecting across the axis or dividing by near-zero values.

## 3. Geometric Optics Approximation

Light propagation is modeled strictly under geometric optics as null geodesics in vacuum spacetime. The model does not simulate:
1. Wave optics, diffraction, and polarization rotation.
2. Dynamic spacetime evolution (Einstein field equations are static background solutions).
3. General relativistic magnetohydrodynamics (GRMHD) of turbulent plasma.
4. Optical depth and scattering within accretion media.

## 4. Data Export Scaling

For single-ray trajectory verification (`--export-ray`) and small parameter-sweep summaries (`kerr_sweep.csv`), the toolchain uses human-readable CSV files. While well suited for inspecting individual geodesics and small tabular studies, plain-text CSV serialization becomes an I/O and storage bottleneck if scaled to multi-million-ray dataset exports; large-scale ray dumps should use binary formats such as `.npy` or HDF5.
