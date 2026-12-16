#pragma once

#include <array>
#include <cassert>
#include <cstddef>

namespace grrt {

struct Matrix4 {
    std::array<double, 16> data{0.0};

    constexpr Matrix4() noexcept = default;

    [[nodiscard]] static constexpr Matrix4 zero() noexcept {
        return Matrix4{};
    }

    [[nodiscard]] constexpr double& operator()(std::size_t row, std::size_t col) noexcept {
        assert(row < 4 && col < 4);
        return data[row * 4 + col];
    }

    [[nodiscard]] constexpr double operator()(std::size_t row, std::size_t col) const noexcept {
        assert(row < 4 && col < 4);
        return data[row * 4 + col];
    }

    [[nodiscard]] constexpr std::array<double, 4> multiply(const std::array<double, 4>& vec) const noexcept {
        std::array<double, 4> res{0.0, 0.0, 0.0, 0.0};
        for (std::size_t r = 0; r < 4; ++r) {
            for (std::size_t c = 0; c < 4; ++c) {
                res[r] += (*this)(r, c) * vec[c];
            }
        }
        return res;
    }

    [[nodiscard]] constexpr Matrix4 multiply(const Matrix4& rhs) const noexcept {
        Matrix4 res;
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t k = 0; k < 4; ++k) {
                const double aik = (*this)(i, k);
                for (std::size_t j = 0; j < 4; ++j) {
                    res(i, j) += aik * rhs(k, j);
                }
            }
        }
        return res;
    }
};

[[nodiscard]] constexpr Matrix4 operator+(Matrix4 lhs, const Matrix4& rhs) noexcept {
    for (std::size_t i = 0; i < 16; ++i) {
        lhs.data[i] += rhs.data[i];
    }
    return lhs;
}

[[nodiscard]] constexpr Matrix4 operator-(Matrix4 lhs, const Matrix4& rhs) noexcept {
    for (std::size_t i = 0; i < 16; ++i) {
        lhs.data[i] -= rhs.data[i];
    }
    return lhs;
}

[[nodiscard]] constexpr Matrix4 operator*(const Matrix4& lhs, const Matrix4& rhs) noexcept {
    return lhs.multiply(rhs);
}

[[nodiscard]] constexpr std::array<double, 4> operator*(const Matrix4& lhs, const std::array<double, 4>& rhs) noexcept {
    return lhs.multiply(rhs);
}

}
