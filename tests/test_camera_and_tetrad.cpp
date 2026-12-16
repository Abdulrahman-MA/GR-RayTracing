#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>
#include "grrt/camera/Camera.hpp"
#include "grrt/camera/ObserverFrame.hpp"
#include "grrt/geodesics/HamiltonianSystem.hpp"
#include "grrt/metrics/KerrMetric.hpp"
#include "grrt/metrics/SchwarzschildMetric.hpp"
#include "grrt/raytracing/RayTracer.hpp"

namespace {

void check_tetrad_orthonormality(const grrt::Metric& metric, const grrt::Coordinates& pos) {
    const grrt::ObserverFrame frame(metric, pos);
    const grrt::Matrix4 g = metric.evaluate_covariant(pos);
    const auto& tetrad = frame.tetrad();

    for (std::size_t a = 0; a < 4; ++a) {
        for (std::size_t b = 0; b < 4; ++b) {
            double inner = 0.0;
            for (std::size_t mu = 0; mu < 4; ++mu) {
                for (std::size_t nu = 0; nu < 4; ++nu) {
                    inner += g(mu, nu) * tetrad[a][mu] * tetrad[b][nu];
                }
            }
            const double expected = (a == b) ? (a == 0 ? -1.0 : 1.0) : 0.0;
            REQUIRE_THAT(inner, Catch::Matchers::WithinAbs(expected, 1e-12));
        }
    }
}

}  // namespace

TEST_CASE("ZAMO tetrad satisfies Minkowski orthonormality", "[camera][tetrad]") {
    constexpr double half_pi = std::numbers::pi * 0.5;

    const grrt::SchwarzschildMetric schw(1.0);
    check_tetrad_orthonormality(schw, grrt::Coordinates(0.0, 10.0, half_pi, 0.0));

    const grrt::KerrMetric kerr(1.0, 0.9);
    // Outside ergosphere
    check_tetrad_orthonormality(kerr, grrt::Coordinates(0.0, 10.0, 1.1, 0.3));
    // Inside ergosphere (r_+ ~ 1.4359 < 1.8 < r_ergo = 2.0 at theta = pi/2)
    check_tetrad_orthonormality(kerr, grrt::Coordinates(0.0, 1.8, half_pi, 0.0));
}

TEST_CASE("Camera generates null future-directed inward-backward rays in all quadrants", "[camera]") {
    constexpr double half_pi = std::numbers::pi * 0.5;

    auto verify_camera_rays = [&](const grrt::Metric& metric, const grrt::Coordinates& pos) {
        grrt::CameraConfig cfg;
        cfg.position = pos;
        cfg.width = 16;
        cfg.height = 16;
        cfg.fov_radians = 0.6;

        const grrt::Camera camera(metric, cfg);
        const grrt::HamiltonianSystem system(metric, true);

        const std::array<std::pair<int, int>, 4> quadrant_pixels{{
            {2, 2},    // top-left
            {13, 2},   // top-right
            {2, 13},   // bottom-left
            {13, 13},  // bottom-right
        }};

        for (const auto& [px, py] : quadrant_pixels) {
            const grrt::GeodesicState ray = camera.generate_ray(px, py);
            REQUIRE_THAT(system.evaluate_hamiltonian(ray), Catch::Matchers::WithinAbs(0.0, 1e-12));
            REQUIRE(ray.p_t() < 0.0);
            REQUIRE(system.evaluate_derivatives(ray).r() < 0.0);
        }

        // Verify continuous pixel overload at screen center
        const grrt::GeodesicState center_ray = camera.generate_ray(8.0, 8.0);
        REQUIRE_THAT(system.evaluate_hamiltonian(center_ray), Catch::Matchers::WithinAbs(0.0, 1e-12));
        REQUIRE(center_ray.p_t() < 0.0);
        REQUIRE(system.evaluate_derivatives(center_ray).r() < 0.0);
    };

    verify_camera_rays(grrt::SchwarzschildMetric(1.0), grrt::Coordinates(0.0, 20.0, half_pi, 0.0));
    verify_camera_rays(grrt::KerrMetric(1.0, 0.9), grrt::Coordinates(0.0, 20.0, 1.2, 0.0));
}

TEST_CASE("Kerr shadow shifts horizontally to the right for positive spin", "[camera][kerr]") {
    constexpr double half_pi = std::numbers::pi * 0.5;
    const grrt::KerrMetric kerr(1.0, 0.9);

    grrt::CameraConfig cam_cfg;
    cam_cfg.position = grrt::Coordinates(0.0, 40.0, half_pi, 0.0);
    cam_cfg.width = 101;
    cam_cfg.height = 101;
    cam_cfg.fov_radians = 0.45;
    const grrt::Camera camera(kerr, cam_cfg);

    grrt::RayTracerConfig rt_cfg;
    rt_cfg.escape_radius = 60.0;
    rt_cfg.capture_margin = 0.05;
    rt_cfg.backward_integration = true;
    rt_cfg.integrator_config.abs_tol = 1e-8;
    rt_cfg.integrator_config.rel_tol = 1e-8;
    rt_cfg.integrator_config.initial_step_size = 0.05;
    rt_cfg.integrator_config.min_step_size = 1e-5;
    rt_cfg.integrator_config.max_step_size = 0.5;
    rt_cfg.integrator_config.max_steps = 20000;
    const grrt::RayTracer tracer(rt_cfg);

    const int mid_y = cam_cfg.height / 2;
    int captured_count = 0;
    int min_x = cam_cfg.width;
    int max_x = -1;
    double sum_x = 0.0;

    for (int px = 0; px < cam_cfg.width; ++px) {
        const auto ray = camera.generate_ray(px, mid_y);
        const auto res = tracer.trace_ray(ray, kerr);
        REQUIRE((res.outcome == grrt::RayOutcome::Captured || res.outcome == grrt::RayOutcome::Escaped));
        if (res.outcome == grrt::RayOutcome::Captured) {
            ++captured_count;
            min_x = std::min(min_x, px);
            max_x = std::max(max_x, px);
            sum_x += static_cast<double>(px) + 0.5;
        }
    }

    REQUIRE(captured_count > 10);
    REQUIRE(min_x > 0);
    REQUIRE(max_x < cam_cfg.width - 1);

    const double center_x = sum_x / static_cast<double>(captured_count);
    REQUIRE(center_x > static_cast<double>(cam_cfg.width) / 2.0);
}

TEST_CASE("ObserverFrame and Camera validate inputs and reject singularities", "[camera][tetrad]") {
    constexpr double half_pi = std::numbers::pi * 0.5;
    const grrt::SchwarzschildMetric schw(1.0);
    const grrt::KerrMetric kerr(1.0, 0.9);

    // Horizon and inside horizon
    REQUIRE_THROWS_AS(
        grrt::ObserverFrame(schw, grrt::Coordinates(0.0, 2.0, half_pi, 0.0)),
        std::invalid_argument);
    REQUIRE_THROWS_AS(
        grrt::ObserverFrame(schw, grrt::Coordinates(0.0, 1.5, half_pi, 0.0)),
        std::invalid_argument);
    REQUIRE_THROWS_AS(
        grrt::ObserverFrame(kerr, grrt::Coordinates(0.0, 1.2, half_pi, 0.0)),
        std::invalid_argument);

    // Polar axis singularity
    REQUIRE_THROWS_AS(
        grrt::ObserverFrame(schw, grrt::Coordinates(0.0, 10.0, 0.0, 0.0)),
        std::invalid_argument);
    REQUIRE_THROWS_AS(
        grrt::ObserverFrame(kerr, grrt::Coordinates(0.0, 10.0, 0.0, 0.0)),
        std::invalid_argument);

    // Camera validation
    grrt::CameraConfig bad_width;
    bad_width.width = 0;
    REQUIRE_THROWS_AS(grrt::Camera(schw, bad_width), std::invalid_argument);

    grrt::CameraConfig bad_height;
    bad_height.height = -4;
    REQUIRE_THROWS_AS(grrt::Camera(schw, bad_height), std::invalid_argument);

    grrt::CameraConfig zero_fov;
    zero_fov.fov_radians = 0.0;
    REQUIRE_THROWS_AS(grrt::Camera(schw, zero_fov), std::invalid_argument);

    grrt::CameraConfig wide_fov;
    wide_fov.fov_radians = std::numbers::pi;
    REQUIRE_THROWS_AS(grrt::Camera(schw, wide_fov), std::invalid_argument);

    grrt::CameraConfig nan_fov;
    nan_fov.fov_radians = std::numeric_limits<double>::quiet_NaN();
    REQUIRE_THROWS_AS(grrt::Camera(schw, nan_fov), std::invalid_argument);
}
