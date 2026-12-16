#pragma once

#include <array>
#include <cassert>
#include <cstddef>

namespace grrt {

struct Coordinates {
    std::array<double, 4> data{0.0, 0.0, 0.0, 0.0};

    constexpr Coordinates() noexcept = default;

    constexpr Coordinates(double t_val, double r_val, double theta_val, double phi_val) noexcept
        : data{t_val, r_val, theta_val, phi_val} {}

    [[nodiscard]] constexpr double& t() noexcept { return data[0]; }
    [[nodiscard]] constexpr double t() const noexcept { return data[0]; }

    [[nodiscard]] constexpr double& r() noexcept { return data[1]; }
    [[nodiscard]] constexpr double r() const noexcept { return data[1]; }

    [[nodiscard]] constexpr double& theta() noexcept { return data[2]; }
    [[nodiscard]] constexpr double theta() const noexcept { return data[2]; }

    [[nodiscard]] constexpr double& phi() noexcept { return data[3]; }
    [[nodiscard]] constexpr double phi() const noexcept { return data[3]; }

    [[nodiscard]] constexpr double& operator[](std::size_t index) noexcept {
        assert(index < 4);
        return data[index];
    }
    [[nodiscard]] constexpr double operator[](std::size_t index) const noexcept {
        assert(index < 4);
        return data[index];
    }
};

}
