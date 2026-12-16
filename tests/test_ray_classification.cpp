#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>
#include "grrt/camera/Camera.hpp"
#include "grrt/metrics/SchwarzschildMetric.hpp"
#include "grrt/raytracing/RayTracer.hpp"

TEST_CASE("Schwarzschild critical impact parameter capture versus escape", "[ray_classification]") {
    const grrt::SchwarzschildMetric metric(1.0);

    grrt::RayTracerConfig config;
    config.escape_radius = 60.0;
    config.capture_margin = 0.05;
    config.backward_integration = false;
    config.integrator_config.abs_tol = 1e-8;
    config.integrator_config.rel_tol = 1e-8;
    config.integrator_config.initial_step_size = 0.02;
    config.integrator_config.min_step_size = 1e-5;
    config.integrator_config.max_step_size = 0.2;
    config.integrator_config.max_steps = 15000;

    const grrt::RayTracer tracer(config);

    const double r_init = 40.0;
    const double theta = std::numbers::pi * 0.5;
    const double pt = -1.0;

    auto make_ray = [&](double b) {
        const double pphi = b;
        const double f = 1.0 - 2.0 / r_init;
        const double pr_squared = (pt * pt / f - pphi * pphi / (r_init * r_init)) / f;
        const double pr = -std::sqrt(std::max(0.0, pr_squared));
        return grrt::GeodesicState(0.0, r_init, theta, 0.0, pt, pr, 0.0, pphi);
    };

    const auto subcritical_ray = make_ray(4.5);
    const auto subcritical_res = tracer.trace_ray(subcritical_ray, metric);
    REQUIRE(subcritical_res.outcome == grrt::RayOutcome::Captured);
    REQUIRE(subcritical_res.max_hamiltonian_drift < 1e-6);

    const auto supercritical_ray = make_ray(6.0);
    const auto supercritical_res = tracer.trace_ray(supercritical_ray, metric);
    REQUIRE(supercritical_res.outcome == grrt::RayOutcome::Escaped);
    REQUIRE(supercritical_res.max_hamiltonian_drift < 1e-6);
}

TEST_CASE("Backward camera-generated rays capture at center and escape at corner", "[ray_classification]") {
    const grrt::SchwarzschildMetric metric(1.0);

    grrt::CameraConfig cam_config;
    cam_config.position = grrt::Coordinates(0.0, 40.0, std::numbers::pi * 0.5, 0.0);
    cam_config.width = 65;
    cam_config.height = 65;
    cam_config.fov_radians = 0.5;

    const grrt::Camera camera(metric, cam_config);

    grrt::RayTracerConfig config;
    config.escape_radius = 60.0;
    config.capture_margin = 0.05;
    config.backward_integration = true;
    config.integrator_config.abs_tol = 1e-8;
    config.integrator_config.rel_tol = 1e-8;
    config.integrator_config.initial_step_size = 0.05;
    config.integrator_config.min_step_size = 1e-5;
    config.integrator_config.max_step_size = 0.5;
    config.integrator_config.max_steps = 15000;

    const grrt::RayTracer tracer(config);

    const auto center_res = tracer.trace_ray(camera.generate_ray(32, 32), metric);
    REQUIRE(center_res.outcome == grrt::RayOutcome::Captured);
    REQUIRE(center_res.max_hamiltonian_drift < 1e-6);

    const auto corner_res = tracer.trace_ray(camera.generate_ray(0, 0), metric);
    REQUIRE(corner_res.outcome == grrt::RayOutcome::Escaped);
    REQUIRE(corner_res.max_hamiltonian_drift < 1e-6);
}

TEST_CASE("Non-finite initial state returns NumericalFailure with zero steps", "[ray_classification]") {
    const grrt::SchwarzschildMetric metric(1.0);
    const grrt::RayTracer tracer;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const grrt::GeodesicState bad_state(0.0, nan, 1.5, 0.0, -1.0, 0.0, 0.0, 0.0);

    const auto res = tracer.trace_ray(bad_state, metric);
    REQUIRE(res.outcome == grrt::RayOutcome::NumericalFailure);
    REQUIRE(res.steps == 0);
}

TEST_CASE("RayTracer records full trajectory matching initial_state, final_state, and step count", "[ray_classification]") {
    const grrt::SchwarzschildMetric metric(1.0);

    grrt::RayTracerConfig config;
    config.escape_radius = 60.0;
    config.capture_margin = 0.05;
    config.backward_integration = false;
    config.integrator_config.abs_tol = 1e-8;
    config.integrator_config.rel_tol = 1e-8;
    config.integrator_config.initial_step_size = 0.05;
    config.integrator_config.min_step_size = 1e-5;
    config.integrator_config.max_step_size = 0.5;
    config.integrator_config.max_steps = 15000;

    const grrt::RayTracer tracer(config);

    const double r_init = 40.0;
    const double theta = std::numbers::pi * 0.5;
    const double pt = -1.0;
    const double f = 1.0 - 2.0 / r_init;

    auto make_ray = [&](double b) {
        const double pphi = b;
        const double pr_sq = (pt * pt / f - pphi * pphi / (r_init * r_init)) / f;
        const double pr = -std::sqrt(std::max(0.0, pr_sq));
        return grrt::GeodesicState(0.0, r_init, theta, 0.0, pt, pr, 0.0, pphi);
    };

    std::vector<grrt::GeodesicState> trajectory(5);

    const auto captured_init = make_ray(4.5);
    const auto captured_res = tracer.trace_ray(captured_init, metric, &trajectory);
    REQUIRE(captured_res.outcome == grrt::RayOutcome::Captured);
    REQUIRE(captured_res.steps > 0);
    REQUIRE(trajectory.size() == captured_res.steps + 1);
    REQUIRE(trajectory.front().data == captured_init.data);
    REQUIRE(trajectory.back().data == captured_res.final_state.data);

    const auto escaped_init = make_ray(10.0);
    const auto escaped_res = tracer.trace_ray(escaped_init, metric, &trajectory);
    REQUIRE(escaped_res.outcome == grrt::RayOutcome::Escaped);
    REQUIRE(escaped_res.steps > 0);
    REQUIRE(trajectory.size() == escaped_res.steps + 1);
    REQUIRE(trajectory.front().data == escaped_init.data);
    REQUIRE(trajectory.back().data == escaped_res.final_state.data);
}
