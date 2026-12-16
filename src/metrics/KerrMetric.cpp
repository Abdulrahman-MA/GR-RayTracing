#include "grrt/metrics/KerrMetric.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace grrt {

namespace {

struct KerrGeometry {
    double r;
    double a;
    double m;
    double sin_theta;
    double cos_theta;
    double sin2;
    double cos2;
    double a2;
    double r2;
    double sigma;
    double delta;
    double inv_sigma;
    double inv_delta;

    KerrGeometry(const Coordinates& x, double mass, double spin) noexcept
        : r(x.r()),
          a(spin),
          m(mass),
          sin_theta(std::sin(x.theta())),
          cos_theta(std::cos(x.theta())),
          sin2(sin_theta * sin_theta),
          cos2(cos_theta * cos_theta),
          a2(a * a),
          r2(r * r),
          sigma(r2 + a2 * cos2),
          delta(r2 - 2.0 * m * r + a2),
          inv_sigma(1.0 / sigma),
          inv_delta(1.0 / delta) {}

    Matrix4 covariant() const noexcept {
        Matrix4 cov;
        cov(0, 0) = -(1.0 - (2.0 * m * r) * inv_sigma);
        cov(0, 3) = -(2.0 * m * a * r * sin2) * inv_sigma;
        cov(3, 0) = cov(0, 3);
        cov(1, 1) = sigma * inv_delta;
        cov(2, 2) = sigma;
        cov(3, 3) = (r2 + a2 + (2.0 * m * a2 * r * sin2) * inv_sigma) * sin2;
        return cov;
    }

    Matrix4 inverse() const noexcept {
        Matrix4 inv;
        const double inv_sigma_delta = inv_sigma * inv_delta;
        inv(0, 0) = -((r2 + a2) * (r2 + a2) - a2 * delta * sin2) * inv_sigma_delta;
        inv(0, 3) = -(2.0 * m * a * r) * inv_sigma_delta;
        inv(3, 0) = inv(0, 3);
        inv(1, 1) = delta * inv_sigma;
        inv(2, 2) = inv_sigma;
        inv(3, 3) = (delta - a2 * sin2) / (sigma * delta * sin2);
        return inv;
    }
};

} // namespace

KerrMetric::KerrMetric(double mass, double spin) : mass_(mass), spin_(spin) {
    if (!std::isfinite(mass_) || !std::isfinite(spin_) || mass_ <= 0.0 || std::abs(spin_) > mass_) {
        throw std::invalid_argument("KerrMetric requires finite mass > 0 and |spin| <= mass");
    }
}

double KerrMetric::horizon_radius() const {
    const double val = mass_ * mass_ - spin_ * spin_;
    return mass_ + std::sqrt(std::max(0.0, val));
}

Matrix4 KerrMetric::evaluate_covariant(const Coordinates& x) const {
    return KerrGeometry(x, mass_, spin_).covariant();
}

Matrix4 KerrMetric::evaluate_inverse(const Coordinates& x) const {
    return KerrGeometry(x, mass_, spin_).inverse();
}

MetricSample KerrMetric::evaluate(const Coordinates& x) const {
    MetricSample sample;
    const KerrGeometry g(x, mass_, spin_);

    sample.covariant = g.covariant();
    sample.inverse = g.inverse();

    const double d_sigma_dr = 2.0 * g.r;
    const double d_sigma_dtheta = -2.0 * g.a2 * g.sin_theta * g.cos_theta;
    const double d_delta_dr = 2.0 * g.r - 2.0 * g.m;

    const double d_inv_sigma_dr = -d_sigma_dr * (g.inv_sigma * g.inv_sigma);
    const double d_inv_sigma_dtheta = -d_sigma_dtheta * (g.inv_sigma * g.inv_sigma);

    Matrix4 dg_dr = Matrix4::zero();
    dg_dr(0, 0) = 2.0 * g.m * (g.inv_sigma + g.r * d_inv_sigma_dr);
    dg_dr(0, 3) = -2.0 * g.m * g.a * g.sin2 * (g.inv_sigma + g.r * d_inv_sigma_dr);
    dg_dr(3, 0) = dg_dr(0, 3);
    dg_dr(1, 1) = (d_sigma_dr * g.delta - g.sigma * d_delta_dr) * (g.inv_delta * g.inv_delta);
    dg_dr(2, 2) = d_sigma_dr;
    dg_dr(3, 3) = 2.0 * g.r * g.sin2 +
                  2.0 * g.m * g.a2 * g.sin2 * g.sin2 * (g.inv_sigma + g.r * d_inv_sigma_dr);

    Matrix4 dg_dtheta = Matrix4::zero();
    dg_dtheta(0, 0) = 2.0 * g.m * g.r * d_inv_sigma_dtheta;
    dg_dtheta(0, 3) = -2.0 * g.m * g.a * g.r *
                      (2.0 * g.sin_theta * g.cos_theta * g.inv_sigma + g.sin2 * d_inv_sigma_dtheta);
    dg_dtheta(3, 0) = dg_dtheta(0, 3);
    dg_dtheta(1, 1) = d_sigma_dtheta * g.inv_delta;
    dg_dtheta(2, 2) = d_sigma_dtheta;
    dg_dtheta(3, 3) = 2.0 * (g.r2 + g.a2) * g.sin_theta * g.cos_theta +
                      2.0 * g.m * g.a2 * g.r *
                          (4.0 * g.sin2 * g.sin_theta * g.cos_theta * g.inv_sigma +
                           g.sin2 * g.sin2 * d_inv_sigma_dtheta);

    const Matrix4 inv = sample.inverse;
    const Matrix4 neg_inv = Matrix4::zero() - inv;

    auto compute_d_inv = [&](const Matrix4& d_cov_mat) {
        Matrix4 temp = d_cov_mat.multiply(inv);
        Matrix4 res = neg_inv.multiply(temp);
        return res;
    };

    sample.derivatives.d_inv[1] = compute_d_inv(dg_dr);
    sample.derivatives.d_inv[2] = compute_d_inv(dg_dtheta);

    return sample;
}

}
