#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include "grrt/metrics/SchwarzschildMetric.hpp"
#include "grrt/objects/AccretionDisk.hpp"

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
