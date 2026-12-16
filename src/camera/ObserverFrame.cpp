#include "grrt/camera/ObserverFrame.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace grrt {

ObserverFrame::ObserverFrame(const Metric& metric, const Coordinates& observer_pos)
    : position_(observer_pos) {
    for (std::size_t i = 0; i < 4; ++i) {
        if (!std::isfinite(observer_pos[i])) {
            throw std::invalid_argument("ObserverFrame: non-finite observer position");
        }
    }

    covariant_ = metric.evaluate_covariant(observer_pos);

    const double g00 = covariant_(0, 0);
    const double g03 = covariant_(0, 3);
    const double g11 = covariant_(1, 1);
    const double g22 = covariant_(2, 2);
    const double g33 = covariant_(3, 3);

    if (!std::isfinite(g00) || !std::isfinite(g03) ||
        !std::isfinite(g11) || !std::isfinite(g22) || !std::isfinite(g33)) {
        throw std::invalid_argument("ObserverFrame: non-finite metric components");
    }

    if (g11 <= 1e-12 || g22 <= 1e-12 || g33 <= 1e-12) {
        throw std::invalid_argument("ObserverFrame: singular spatial metric component at observer position");
    }

    const double omega = -g03 / g33;
    const double alpha2 = -g00 + omega * omega * g33;
    if (!std::isfinite(alpha2) || alpha2 <= 1e-12) {
        throw std::invalid_argument("ObserverFrame: observer position is inside or at the horizon");
    }

    const double alpha = std::sqrt(alpha2);

    tetrad_[0] = Coordinates(1.0 / alpha, 0.0, 0.0, omega / alpha);
    tetrad_[1] = Coordinates(0.0, 1.0 / std::sqrt(g11), 0.0, 0.0);
    tetrad_[2] = Coordinates(0.0, 0.0, 1.0 / std::sqrt(g22), 0.0);
    tetrad_[3] = Coordinates(0.0, 0.0, 0.0, 1.0 / std::sqrt(g33));
}

std::array<double, 4> ObserverFrame::local_to_coordinate_momentum(
    double n1, double n2, double n3) const {
    if (!std::isfinite(n1) || !std::isfinite(n2) || !std::isfinite(n3)) {
        throw std::invalid_argument("ObserverFrame: non-finite local direction components");
    }

    const double norm = std::sqrt(n1 * n1 + n2 * n2 + n3 * n3);
    if (!std::isfinite(norm) || norm <= 1e-14) {
        throw std::invalid_argument("ObserverFrame: zero local direction vector");
    }

    n1 /= norm;
    n2 /= norm;
    n3 /= norm;

    std::array<double, 4> p_up{0.0, 0.0, 0.0, 0.0};
    for (std::size_t mu = 0; mu < 4; ++mu) {
        p_up[mu] = tetrad_[0][mu] -
                   n1 * tetrad_[1][mu] -
                   n2 * tetrad_[2][mu] -
                   n3 * tetrad_[3][mu];
    }
    return p_up;
}

std::array<double, 4> ObserverFrame::lower_momentum(
    const std::array<double, 4>& contravariant_p) const {
    return covariant_.multiply(contravariant_p);
}

}
