#include "grrt/camera/Camera.hpp"
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace grrt {

Camera::Camera(const Metric& metric, CameraConfig config)
    : config_(config),
      frame_(metric, config.position) {
    if (config_.width <= 0 || config_.height <= 0) {
        throw std::invalid_argument("Camera: width and height must be positive");
    }
    if (!std::isfinite(config_.fov_radians) || config_.fov_radians <= 0.0 ||
        config_.fov_radians >= std::numbers::pi) {
        throw std::invalid_argument("Camera: fov_radians must be finite and in (0, pi)");
    }

    tan_half_fov_ = std::tan(config_.fov_radians * 0.5);
    aspect_ratio_ = static_cast<double>(config_.width) / static_cast<double>(config_.height);
}

GeodesicState Camera::generate_ray(double px, double py) const {
    const double u = (2.0 * px / static_cast<double>(config_.width) - 1.0) * tan_half_fov_ * aspect_ratio_;
    const double v = (1.0 - 2.0 * py / static_cast<double>(config_.height)) * tan_half_fov_;

    const double dir1 = -1.0;
    const double dir2 = -v;
    const double dir3 = u;
    const double norm = std::sqrt(dir1 * dir1 + dir2 * dir2 + dir3 * dir3);

    const double n1 = dir1 / norm;
    const double n2 = dir2 / norm;
    const double n3 = dir3 / norm;

    const std::array<double, 4> p_contra = frame_.local_to_coordinate_momentum(n1, n2, n3);
    const std::array<double, 4> p_cov = frame_.lower_momentum(p_contra);

    return GeodesicState(frame_.position(), p_cov);
}

GeodesicState Camera::generate_ray(int pixel_x, int pixel_y) const {
    return generate_ray(static_cast<double>(pixel_x) + 0.5, static_cast<double>(pixel_y) + 0.5);
}

}
