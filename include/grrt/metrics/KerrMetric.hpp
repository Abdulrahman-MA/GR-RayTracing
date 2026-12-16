#pragma once

#include "grrt/metrics/Metric.hpp"

namespace grrt {

class KerrMetric final : public Metric {
public:
    explicit KerrMetric(double mass = 1.0, double spin = 0.0);

    [[nodiscard]] MetricSample evaluate(const Coordinates& x) const override;
    [[nodiscard]] Matrix4 evaluate_covariant(const Coordinates& x) const override;
    [[nodiscard]] Matrix4 evaluate_inverse(const Coordinates& x) const override;
    [[nodiscard]] bool is_stationary_axisymmetric() const noexcept override { return true; }
    [[nodiscard]] double horizon_radius() const override;
    [[nodiscard]] double mass() const noexcept override { return mass_; }
    [[nodiscard]] double spin() const noexcept override { return spin_; }

private:
    double mass_{1.0};
    double spin_{0.0};
};

}
