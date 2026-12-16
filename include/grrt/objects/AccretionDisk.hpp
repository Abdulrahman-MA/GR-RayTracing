#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include "grrt/geodesics/GeodesicState.hpp"
#include "grrt/metrics/Metric.hpp"

namespace grrt {

struct DiskIntersection {
    bool hit{false};
    double r{0.0};
    double phi{0.0};
    double frequency_shift{1.0};
    double intensity{0.0};
};

class AccretionDisk {
public:
    explicit AccretionDisk(double r_in = 6.0, double r_out = 20.0, bool enabled = false) noexcept
        : r_in_(r_in), r_out_(r_out), enabled_(enabled) {}

    [[nodiscard]] static double kerr_prograde_isco(double mass, double spin) {
        if (!std::isfinite(mass) || mass <= 0.0 || !std::isfinite(spin) || std::abs(spin) > mass) {
            throw std::invalid_argument("AccretionDisk::kerr_prograde_isco: require mass > 0 and |spin| <= mass");
        }
        const double a_star = spin / mass;
        const double z1 = 1.0 + std::cbrt(1.0 - a_star * a_star) *
                                    (std::cbrt(1.0 + a_star) + std::cbrt(1.0 - a_star));
        const double z2 = std::sqrt(3.0 * a_star * a_star + z1 * z1);
        const double sign = (a_star >= 0.0) ? 1.0 : -1.0;
        const double radical = std::max(0.0, (3.0 - z1) * (3.0 + z1 + 2.0 * z2));
        return mass * (3.0 + z2 - sign * std::sqrt(radical));
    }

    [[nodiscard]] bool is_enabled() const noexcept { return enabled_; }
    void set_enabled(bool enabled) noexcept { enabled_ = enabled; }

    [[nodiscard]] double r_in() const noexcept { return r_in_; }
    [[nodiscard]] double r_out() const noexcept { return r_out_; }

    [[nodiscard]] DiskIntersection check_crossing(
        const GeodesicState& prev_state,
        const GeodesicState& curr_state,
        const Metric& metric,
        double observer_energy = 1.0) const {
        DiskIntersection result;
        if (!enabled_) {
            return result;
        }
        if (!prev_state.is_finite() || !curr_state.is_finite()) {
            return result;
        }

        constexpr double half_pi = std::numbers::pi * 0.5;
        const double th1 = prev_state.theta() - half_pi;
        const double th2 = curr_state.theta() - half_pi;

        if (th1 == 0.0 || th1 * th2 > 0.0) {
            return result;
        }

        const double denom = th1 - th2;
        const double frac = (std::abs(denom) > 1e-14) ? std::clamp(th1 / denom, 0.0, 1.0) : 0.5;
        const double r_cross = prev_state.r() + frac * (curr_state.r() - prev_state.r());
        const double phi_cross = prev_state.phi() + frac * (curr_state.phi() - prev_state.phi());

        if (!std::isfinite(r_cross) || r_cross < r_in_ || r_cross > r_out_) {
            return result;
        }

        const double mass = metric.mass();
        const double spin = metric.spin();
        const double r32 = std::pow(r_cross, 1.5);
        const double sqrt_m = std::sqrt(mass);
        const double omega_k = sqrt_m / (r32 + spin * sqrt_m);

        const Matrix4 g_cov = metric.evaluate_covariant(Coordinates{0.0, r_cross, half_pi, phi_cross});
        const double denom_ut = -g_cov(0, 0) - 2.0 * g_cov(0, 3) * omega_k - g_cov(3, 3) * omega_k * omega_k;
        if (!(denom_ut > 0.0) || !std::isfinite(denom_ut)) {
            return result;
        }
        const double u_t = 1.0 / std::sqrt(denom_ut);

        const double pt = prev_state.p_t() + frac * (curr_state.p_t() - prev_state.p_t());
        const double pphi = prev_state.p_phi() + frac * (curr_state.p_phi() - prev_state.p_phi());
        const double denom_g = -u_t * (pt + omega_k * pphi);
        if (!(denom_g > 1e-12) || !std::isfinite(denom_g)) {
            return result;
        }

        const double g = observer_energy / denom_g;
        if (!std::isfinite(g) || g <= 0.0) {
            return result;
        }

        result.hit = true;
        result.r = r_cross;
        result.phi = phi_cross;
        result.frequency_shift = g;

        constexpr double peak = 46656.0 / 823543.0;
        const double ratio_r = r_in_ / r_cross;
        const double base_intensity = (std::pow(ratio_r, 3.0) * (1.0 - std::sqrt(ratio_r))) / peak;
        result.intensity = std::max(0.0, base_intensity) * std::pow(g, 4.0);

        return result;
    }

private:
    double r_in_{6.0};
    double r_out_{20.0};
    bool enabled_{false};
};

}
