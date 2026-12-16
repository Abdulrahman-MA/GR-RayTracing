#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <stdexcept>
#include "grrt/metrics/KerrMetric.hpp"
#include "grrt/metrics/SchwarzschildMetric.hpp"

namespace {

void check_d_inv_finite_difference(
    const grrt::Metric& metric, const grrt::Coordinates& coords, double tol) {
    const double eps = 1e-6;
    const grrt::MetricSample sample = metric.evaluate(coords);

    const grrt::Matrix4 inv_r_plus = metric.evaluate_inverse(
        grrt::Coordinates(coords.t(), coords.r() + eps, coords.theta(), coords.phi()));
    const grrt::Matrix4 inv_r_minus = metric.evaluate_inverse(
        grrt::Coordinates(coords.t(), coords.r() - eps, coords.theta(), coords.phi()));

    const grrt::Matrix4 inv_th_plus = metric.evaluate_inverse(
        grrt::Coordinates(coords.t(), coords.r(), coords.theta() + eps, coords.phi()));
    const grrt::Matrix4 inv_th_minus = metric.evaluate_inverse(
        grrt::Coordinates(coords.t(), coords.r(), coords.theta() - eps, coords.phi()));

    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            const double fd_dr = (inv_r_plus(i, j) - inv_r_minus(i, j)) / (2.0 * eps);
            const double fd_dth = (inv_th_plus(i, j) - inv_th_minus(i, j)) / (2.0 * eps);

            REQUIRE_THAT(sample.derivatives.d_inv[0](i, j), Catch::Matchers::WithinAbs(0.0, 1e-14));
            REQUIRE_THAT(sample.derivatives.d_inv[1](i, j), Catch::Matchers::WithinAbs(fd_dr, tol));
            REQUIRE_THAT(sample.derivatives.d_inv[2](i, j), Catch::Matchers::WithinAbs(fd_dth, tol));
            REQUIRE_THAT(sample.derivatives.d_inv[3](i, j), Catch::Matchers::WithinAbs(0.0, 1e-14));
        }
    }
}

}  // namespace

TEST_CASE("Schwarzschild metric inverse and symmetry", "[metrics]") {
    grrt::SchwarzschildMetric metric(1.0);
    const grrt::Coordinates coords(0.0, 10.0, 1.5707963267948966, 0.5);
    const grrt::MetricSample sample = metric.evaluate(coords);
    const grrt::Matrix4 cov = metric.evaluate_covariant(coords);
    const grrt::Matrix4 inv = metric.evaluate_inverse(coords);

    REQUIRE(metric.is_stationary_axisymmetric());

    for (std::size_t mu = 0; mu < 4; ++mu) {
        for (std::size_t nu = 0; nu < 4; ++nu) {
            REQUIRE(sample.covariant(mu, nu) == sample.covariant(nu, mu));
            REQUIRE(sample.inverse(mu, nu) == sample.inverse(nu, mu));
            REQUIRE_THAT(cov(mu, nu), Catch::Matchers::WithinAbs(sample.covariant(mu, nu), 1e-14));
            REQUIRE_THAT(inv(mu, nu), Catch::Matchers::WithinAbs(sample.inverse(mu, nu), 1e-14));
        }
    }

    const grrt::Matrix4 identity = sample.covariant * sample.inverse;
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            const double expected = (i == j) ? 1.0 : 0.0;
            REQUIRE_THAT(identity(i, j), Catch::Matchers::WithinAbs(expected, 1e-12));
        }
    }
}

TEST_CASE("Kerr metric reduces to Schwarzschild at zero spin", "[metrics]") {
    grrt::SchwarzschildMetric schw(1.0);
    grrt::KerrMetric kerr(1.0, 0.0);

    const grrt::Coordinates coords(0.0, 8.0, 1.2, 0.3);
    const grrt::MetricSample sample_schw = schw.evaluate(coords);
    const grrt::MetricSample sample_kerr = kerr.evaluate(coords);

    REQUIRE(kerr.is_stationary_axisymmetric());

    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            REQUIRE_THAT(sample_kerr.covariant(i, j), Catch::Matchers::WithinAbs(sample_schw.covariant(i, j), 1e-12));
            REQUIRE_THAT(sample_kerr.inverse(i, j), Catch::Matchers::WithinAbs(sample_schw.inverse(i, j), 1e-12));
            for (std::size_t axis = 0; axis < 4; ++axis) {
                REQUIRE_THAT(
                    sample_kerr.derivatives.d_inv[axis](i, j),
                    Catch::Matchers::WithinAbs(sample_schw.derivatives.d_inv[axis](i, j), 1e-12));
            }
        }
    }
}

TEST_CASE("Kerr metric inverse and symmetry with non-zero spin", "[metrics]") {
    grrt::KerrMetric kerr(1.0, 0.9);
    const grrt::Coordinates coords(0.0, 6.0, 0.8, 1.1);
    const grrt::MetricSample sample = kerr.evaluate(coords);
    const grrt::Matrix4 cov = kerr.evaluate_covariant(coords);
    const grrt::Matrix4 inv = kerr.evaluate_inverse(coords);

    REQUIRE(kerr.is_stationary_axisymmetric());

    for (std::size_t mu = 0; mu < 4; ++mu) {
        for (std::size_t nu = 0; nu < 4; ++nu) {
            REQUIRE_THAT(sample.covariant(mu, nu), Catch::Matchers::WithinAbs(sample.covariant(nu, mu), 1e-14));
            REQUIRE_THAT(sample.inverse(mu, nu), Catch::Matchers::WithinAbs(sample.inverse(nu, mu), 1e-14));
            REQUIRE_THAT(cov(mu, nu), Catch::Matchers::WithinAbs(sample.covariant(mu, nu), 1e-14));
            REQUIRE_THAT(inv(mu, nu), Catch::Matchers::WithinAbs(sample.inverse(mu, nu), 1e-14));
        }
    }

    const grrt::Matrix4 identity = sample.covariant * sample.inverse;
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            const double expected = (i == j) ? 1.0 : 0.0;
            REQUIRE_THAT(identity(i, j), Catch::Matchers::WithinAbs(expected, 1e-11));
        }
    }
}

TEST_CASE("Metric inverse derivatives match central finite differences", "[metrics]") {
    const grrt::SchwarzschildMetric schw(1.0);
    const grrt::KerrMetric kerr(1.0, 0.9);

    check_d_inv_finite_difference(schw, grrt::Coordinates(0.0, 5.5, 1.1, 0.4), 1e-7);
    check_d_inv_finite_difference(kerr, grrt::Coordinates(0.0, 4.5, 0.85, 1.1), 1e-7);
    check_d_inv_finite_difference(kerr, grrt::Coordinates(0.0, 1.8, 1.3, 0.2), 1e-6);
}

TEST_CASE("Metric constructors reject invalid mass or super-extremal spin", "[metrics]") {
    REQUIRE_THROWS_AS(grrt::SchwarzschildMetric(0.0), std::invalid_argument);
    REQUIRE_THROWS_AS(grrt::SchwarzschildMetric(-1.0), std::invalid_argument);
    REQUIRE_THROWS_AS(grrt::KerrMetric(0.0, 0.0), std::invalid_argument);
    REQUIRE_THROWS_AS(grrt::KerrMetric(1.0, 1.5), std::invalid_argument);
    REQUIRE_THROWS_AS(grrt::KerrMetric(1.0, -1.5), std::invalid_argument);
}
