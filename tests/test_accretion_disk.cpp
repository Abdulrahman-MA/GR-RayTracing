#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include "grrt/camera/Camera.hpp"
#include "grrt/metrics/SchwarzschildMetric.hpp"
#include "grrt/objects/AccretionDisk.hpp"
#include "grrt/raytracing/RayTracer.hpp"
#include "grrt/rendering/Renderer.hpp"

TEST_CASE("Kerr prograde ISCO radius matches Bardeen-Press-Teukolsky values", "[accretion_disk]") {
    REQUIRE_THAT(grrt::AccretionDisk::kerr_prograde_isco(1.0, 0.0), Catch::Matchers::WithinAbs(6.0, 1e-12));
    REQUIRE_THAT(grrt::AccretionDisk::kerr_prograde_isco(1.0, 0.9), Catch::Matchers::WithinAbs(2.32088, 1e-4));
    REQUIRE_THAT(grrt::AccretionDisk::kerr_prograde_isco(1.0, 1.0), Catch::Matchers::WithinAbs(1.0, 1e-6));

    REQUIRE_THROWS_AS(grrt::AccretionDisk::kerr_prograde_isco(0.0, 0.0), std::invalid_argument);
    REQUIRE_THROWS_AS(grrt::AccretionDisk::kerr_prograde_isco(1.0, 1.2), std::invalid_argument);
}

TEST_CASE("AccretionDisk does not register false hit when starting on equator", "[accretion_disk]") {
    constexpr double half_pi = std::numbers::pi * 0.5;
    const grrt::SchwarzschildMetric metric(1.0);
    const grrt::AccretionDisk disk(6.0, 20.0, true);

    const grrt::GeodesicState on_equator(0.0, 10.0, half_pi, 0.0, -1.0, -0.5, -0.1, 0.0);
    const grrt::GeodesicState off_equator(0.1, 9.95, half_pi - 0.01, 0.0, -1.0, -0.5, -0.1, 0.0);

    const auto hit_leaving = disk.check_crossing(on_equator, off_equator, metric, 1.0);
    REQUIRE_FALSE(hit_leaving.hit);

    const auto hit_in_plane = disk.check_crossing(on_equator, on_equator, metric, 1.0);
    REQUIRE_FALSE(hit_in_plane.hit);
}

TEST_CASE("AccretionDisk exact gravitational redshift at Schwarzschild ISCO r = 6M", "[accretion_disk]") {
    constexpr double half_pi = std::numbers::pi * 0.5;
    const grrt::SchwarzschildMetric metric(1.0);
    const grrt::AccretionDisk disk(6.0, 20.0, true);

    const double r = 6.0;
    const double f = 1.0 - 2.0 / r;
    const double pr = -1.0 / f;  // radial null photon with pt = -1, pphi = 0

    const grrt::GeodesicState prev(0.0, r, half_pi + 0.01, 0.0, -1.0, pr, -0.05, 0.0);
    const grrt::GeodesicState curr(0.1, r, half_pi - 0.01, 0.0, -1.0, pr, -0.05, 0.0);

    const auto hit = disk.check_crossing(prev, curr, metric, 1.0);
    REQUIRE(hit.hit);
    REQUIRE_THAT(hit.r, Catch::Matchers::WithinAbs(6.0, 1e-12));
    REQUIRE_THAT(hit.frequency_shift, Catch::Matchers::WithinAbs(1.0 / std::sqrt(2.0), 1e-10));
}

TEST_CASE("AccretionDisk Doppler asymmetry and normalized g^4 bolometric intensity", "[accretion_disk]") {
    constexpr double half_pi = std::numbers::pi * 0.5;
    const grrt::SchwarzschildMetric metric(1.0);
    const double r_in = 6.0;
    const grrt::AccretionDisk disk(r_in, 20.0, true);

    // Peak of unnormalized profile f(r) = (r_in/r)^3 * (1 - sqrt(r_in/r)) occurs at r = (49/36)*r_in
    const double r_peak = (49.0 / 36.0) * r_in;
    const double f = 1.0 - 2.0 / r_peak;
    const double pt = -1.0;
    const double pphi_mag = 7.0;
    const double pr_sq = (pt * pt / f - (pphi_mag * pphi_mag) / (r_peak * r_peak)) / f;
    REQUIRE(pr_sq > 0.0);
    const double pr = -std::sqrt(pr_sq);

    const grrt::GeodesicState prev_app(0.0, r_peak, half_pi + 0.01, 0.0, pt, pr, -0.05, +pphi_mag);
    const grrt::GeodesicState curr_app(0.1, r_peak, half_pi - 0.01, 0.0, pt, pr, -0.05, +pphi_mag);
    const auto hit_app = disk.check_crossing(prev_app, curr_app, metric, 1.0);

    const grrt::GeodesicState prev_rec(0.0, r_peak, half_pi + 0.01, 0.0, pt, pr, -0.05, -pphi_mag);
    const grrt::GeodesicState curr_rec(0.1, r_peak, half_pi - 0.01, 0.0, pt, pr, -0.05, -pphi_mag);
    const auto hit_rec = disk.check_crossing(prev_rec, curr_rec, metric, 1.0);

    REQUIRE(hit_app.hit);
    REQUIRE(hit_rec.hit);

    // Approaching side is blueshifted (g > 1), receding side is redshifted (g < 1)
    REQUIRE(hit_app.frequency_shift > 1.0);
    REQUIRE(hit_rec.frequency_shift < 1.0);
    REQUIRE(hit_app.intensity > hit_rec.intensity);

    // Normalized radial flux at r_peak equals 1.0, so intensity == g^4
    REQUIRE_THAT(hit_app.intensity, Catch::Matchers::WithinAbs(std::pow(hit_app.frequency_shift, 4.0), 1e-10));
    REQUIRE_THAT(hit_rec.intensity, Catch::Matchers::WithinAbs(std::pow(hit_rec.frequency_shift, 4.0), 1e-10));
    REQUIRE(hit_app.intensity > 0.1);
    REQUIRE(hit_rec.intensity > 0.1);
}

TEST_CASE("Renderer 16x16 smoke test with accretion disk, sky backgrounds, and AA", "[accretion_disk]") {
    const grrt::SchwarzschildMetric metric(1.0);

    grrt::CameraConfig cam_config;
    cam_config.position = grrt::Coordinates(0.0, 40.0, 1.35, 0.0);
    cam_config.width = 16;
    cam_config.height = 16;
    cam_config.fov_radians = 1.2;
    const grrt::Camera camera(metric, cam_config);

    grrt::RayTracerConfig tracer_config;
    tracer_config.escape_radius = 80.0;
    tracer_config.capture_margin = 0.05;
    tracer_config.integrator_config.abs_tol = 1e-7;
    tracer_config.integrator_config.rel_tol = 1e-7;
    tracer_config.integrator_config.initial_step_size = 0.05;
    tracer_config.integrator_config.min_step_size = 1e-5;
    tracer_config.integrator_config.max_step_size = 0.5;
    tracer_config.integrator_config.max_steps = 10000;
    tracer_config.disk = grrt::AccretionDisk(6.0, 20.0, true);
    const grrt::RayTracer tracer(tracer_config);

    auto has_lit_pixel = [](const grrt::Image& img) {
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                const auto px = img.get_pixel(x, y);
                if (px.r > 0 || px.g > 0 || px.b > 0) {
                    return true;
                }
            }
        }
        return false;
    };

    for (const auto bg_mode : {grrt::BackgroundMode::Stars, grrt::BackgroundMode::Grid}) {
        grrt::RenderConfig render_config;
        render_config.background_mode = bg_mode;
        render_config.aa_samples = 2;
        render_config.num_threads = 2;
        const grrt::Renderer renderer(render_config);

        grrt::RenderStats stats;
        const grrt::Image img = renderer.render(camera, metric, tracer, &stats);

        REQUIRE(img.width() == 16);
        REQUIRE(img.height() == 16);
        REQUIRE(stats.numerical_failures == 0);
        REQUIRE(stats.max_steps == 0);
        REQUIRE(stats.disk_intersections > 0);
        REQUIRE(stats.escaped > 0);
        REQUIRE(stats.captured + stats.escaped + stats.disk_intersections == 16u * 16u * 4u);
        REQUIRE(has_lit_pixel(img));
    }
}
