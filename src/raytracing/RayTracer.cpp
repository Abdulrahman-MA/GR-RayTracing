#include "grrt/raytracing/RayTracer.hpp"
#include <algorithm>
#include <cmath>
#include "grrt/geodesics/HamiltonianSystem.hpp"

namespace grrt {

RayResult RayTracer::trace_ray(
    const GeodesicState& initial_state,
    const Metric& metric,
    std::vector<GeodesicState>* out_trajectory) const {
    RayResult result;
    GeodesicState current_state = initial_state;

    const double init_dt = config_.integrator_config.initial_step_size;
    const double min_dt = config_.integrator_config.min_step_size;
    const double max_dt = config_.integrator_config.max_step_size;

    if (!current_state.is_finite() ||
        !(init_dt > 0.0) || !std::isfinite(init_dt) ||
        !(min_dt > 0.0) || !std::isfinite(min_dt) ||
        !(max_dt >= min_dt) || !std::isfinite(max_dt)) {
        if (out_trajectory != nullptr) {
            out_trajectory->clear();
        }
        result.outcome = RayOutcome::NumericalFailure;
        result.steps = 0;
        result.final_state = current_state;
        return result;
    }

    if (out_trajectory != nullptr) {
        out_trajectory->clear();
        out_trajectory->push_back(initial_state);
    }

    const double r_horizon = metric.horizon_radius();
    const double capture_radius = r_horizon + config_.capture_margin;

    const HamiltonianSystem system(metric, config_.backward_integration);
    Integrator<GeodesicState, HamiltonianSystem> integrator(config_.integrator_config);

    result.initial_hamiltonian = system.evaluate_hamiltonian(current_state);

    double observer_energy = -initial_state.p_t();
    {
        const Matrix4 g_cov_obs = metric.evaluate_covariant(initial_state.position());
        const double g00 = g_cov_obs(0, 0);
        const double g03 = g_cov_obs(0, 3);
        const double g33 = g_cov_obs(3, 3);
        if (std::isfinite(g00) && std::isfinite(g03) && std::isfinite(g33) && g33 > 1e-12) {
            const double omega = -g03 / g33;
            const double alpha2 = -g00 + omega * omega * g33;
            if (std::isfinite(alpha2) && alpha2 > 1e-12) {
                observer_energy = -(initial_state.p_t() + omega * initial_state.p_phi()) / std::sqrt(alpha2);
            }
        }
        if (!std::isfinite(observer_energy) || observer_energy <= 0.0) {
            observer_energy = 1.0;
        }
    }

    double max_drift = 0.0;
    double dt = std::clamp(init_dt, min_dt, max_dt);

    for (std::size_t iter = 0; iter < config_.integrator_config.max_steps; ++iter) {
        if (!current_state.is_finite() || std::abs(std::sin(current_state.theta())) < 1e-7) {
            result.outcome = RayOutcome::NumericalFailure;
            result.final_state = current_state;
            result.max_hamiltonian_drift = max_drift;
            return result;
        }

        const double r = current_state.r();
        if (r <= capture_radius) {
            result.outcome = RayOutcome::Captured;
            result.final_state = current_state;
            result.max_hamiltonian_drift = max_drift;
            return result;
        }

        if (r >= config_.escape_radius) {
            result.outcome = RayOutcome::Escaped;
            result.final_state = current_state;
            result.max_hamiltonian_drift = max_drift;
            return result;
        }

        const auto step_res = integrator.adaptive_dormand_prince_step(system, current_state, dt);

        if (!std::isfinite(step_res.error_ratio) || !step_res.next_state.is_finite()) {
            if (dt > min_dt) {
                ++result.rejected_steps;
                dt = std::max(min_dt, 0.5 * dt);
                continue;
            }
            result.outcome = RayOutcome::NumericalFailure;
            result.final_state = current_state;
            result.max_hamiltonian_drift = max_drift;
            return result;
        }

        if (!step_res.accepted) {
            if (dt <= min_dt) {
                result.outcome = RayOutcome::NumericalFailure;
                result.final_state = current_state;
                result.max_hamiltonian_drift = max_drift;
                return result;
            }
            ++result.rejected_steps;
            dt = step_res.next_dt;
            continue;
        }

        if (step_res.next_state.r() <= r_horizon) {
            if (dt > min_dt) {
                ++result.rejected_steps;
                dt = std::max(min_dt, 0.5 * dt);
                continue;
            }
            if (step_res.next_state.r() <= 0.0) {
                result.outcome = RayOutcome::NumericalFailure;
                result.final_state = current_state;
                result.max_hamiltonian_drift = max_drift;
                return result;
            }
        }

        dt = step_res.next_dt;
        ++result.steps;
        if (out_trajectory != nullptr) {
            out_trajectory->push_back(step_res.next_state);
        }

        if (config_.disk.is_enabled()) {
            const auto disk_hit = config_.disk.check_crossing(
                current_state, step_res.next_state, metric, observer_energy);
            if (disk_hit.hit) {
                if (config_.track_hamiltonian_drift &&
                    step_res.next_state.r() > capture_radius &&
                    std::abs(std::sin(step_res.next_state.theta())) >= 1e-7) {
                    const double h = system.evaluate_hamiltonian(step_res.next_state);
                    if (std::isfinite(h) && std::isfinite(result.initial_hamiltonian)) {
                        max_drift = std::max(max_drift, std::abs(h - result.initial_hamiltonian));
                    }
                }
                result.outcome = RayOutcome::DiskIntersection;
                result.disk_intersection = disk_hit;
                result.final_state = step_res.next_state;
                result.max_hamiltonian_drift = max_drift;
                return result;
            }
        }

        current_state = step_res.next_state;
        if (config_.track_hamiltonian_drift &&
            current_state.r() > capture_radius &&
            std::abs(std::sin(current_state.theta())) >= 1e-7) {
            const double h = system.evaluate_hamiltonian(current_state);
            if (std::isfinite(h) && std::isfinite(result.initial_hamiltonian)) {
                max_drift = std::max(max_drift, std::abs(h - result.initial_hamiltonian));
            }
        }
    }

    result.outcome = RayOutcome::MaximumSteps;
    result.final_state = current_state;
    result.max_hamiltonian_drift = max_drift;
    return result;
}

}
