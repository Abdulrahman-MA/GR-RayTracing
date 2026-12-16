#include "grrt/metrics/SchwarzschildMetric.hpp"
#include <cmath>
#include <stdexcept>

namespace grrt {

namespace {

Matrix4 make_covariant(double r, double f, double sin2_theta) noexcept {
    Matrix4 cov;
    cov(0, 0) = -f;
    cov(1, 1) = 1.0 / f;
    cov(2, 2) = r * r;
    cov(3, 3) = r * r * sin2_theta;
    return cov;
}

Matrix4 make_inverse(double r, double f, double inv_f, double sin2_theta) noexcept {
    Matrix4 inv;
    inv(0, 0) = -inv_f;
    inv(1, 1) = f;
    inv(2, 2) = 1.0 / (r * r);
    inv(3, 3) = 1.0 / (r * r * sin2_theta);
    return inv;
}

} // namespace

SchwarzschildMetric::SchwarzschildMetric(double mass) : mass_(mass) {
    if (!std::isfinite(mass_) || mass_ <= 0.0) {
        throw std::invalid_argument("SchwarzschildMetric requires finite positive mass");
    }
}

double SchwarzschildMetric::horizon_radius() const {
    return 2.0 * mass_;
}

Matrix4 SchwarzschildMetric::evaluate_covariant(const Coordinates& x) const {
    const double r = x.r();
    const double sin_theta = std::sin(x.theta());
    const double sin2_theta = sin_theta * sin_theta;
    const double f = 1.0 - (2.0 * mass_) / r;
    return make_covariant(r, f, sin2_theta);
}

Matrix4 SchwarzschildMetric::evaluate_inverse(const Coordinates& x) const {
    const double r = x.r();
    const double sin_theta = std::sin(x.theta());
    const double sin2_theta = sin_theta * sin_theta;
    const double f = 1.0 - (2.0 * mass_) / r;
    const double inv_f = 1.0 / f;
    return make_inverse(r, f, inv_f, sin2_theta);
}

MetricSample SchwarzschildMetric::evaluate(const Coordinates& x) const {
    MetricSample sample;
    const double r = x.r();
    const double theta = x.theta();
    const double sin_theta = std::sin(theta);
    const double cos_theta = std::cos(theta);
    const double sin2_theta = sin_theta * sin_theta;

    const double f = 1.0 - (2.0 * mass_) / r;
    const double inv_f = 1.0 / f;

    sample.covariant = make_covariant(r, f, sin2_theta);
    sample.inverse = make_inverse(r, f, inv_f, sin2_theta);

    const double df_dr = (2.0 * mass_) / (r * r);
    const double d_inv_f_dr = -df_dr * (inv_f * inv_f);

    sample.derivatives.d_inv[1](0, 0) = -d_inv_f_dr;
    sample.derivatives.d_inv[1](1, 1) = df_dr;
    sample.derivatives.d_inv[1](2, 2) = -2.0 / (r * r * r);
    sample.derivatives.d_inv[1](3, 3) = -2.0 / (r * r * r * sin2_theta);

    sample.derivatives.d_inv[2](3, 3) = -2.0 * cos_theta / (r * r * sin2_theta * sin_theta);

    return sample;
}

}
