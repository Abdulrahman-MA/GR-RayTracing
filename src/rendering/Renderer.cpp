#include "grrt/rendering/Renderer.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <thread>
#include <vector>

namespace grrt {

namespace {

struct LinearRGB {
    double r{0.0};
    double g{0.0};
    double b{0.0};

    LinearRGB& operator+=(const LinearRGB& rhs) noexcept {
        r += rhs.r;
        g += rhs.g;
        b += rhs.b;
        return *this;
    }

    LinearRGB operator*(double s) const noexcept {
        return {r * s, g * s, b * s};
    }
};

struct SkyDirection {
    double dx{0.0};
    double dy{0.0};
    double dz{1.0};
    double theta{0.0};
    double phi{0.0};
};

LinearRGB srgb_to_linear(ColorRGB c) noexcept {
    auto to_lin = [](std::uint8_t v) noexcept {
        return std::pow(static_cast<double>(v) / 255.0, 2.2);
    };
    return {to_lin(c.r), to_lin(c.g), to_lin(c.b)};
}

double aces_filmic(double c) noexcept {
    c = std::max(0.0, c);
    return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14);
}

std::uint8_t linear_to_srgb_byte(double c) noexcept {
    const double mapped = aces_filmic(c);
    const double clamped = std::clamp(mapped, 0.0, 1.0);
    const double gamma = std::pow(clamped, 1.0 / 2.2);
    return static_cast<std::uint8_t>(std::clamp(std::lround(gamma * 255.0), 0L, 255L));
}

ColorRGB encode_linear_srgb(const LinearRGB& c) noexcept {
    return ColorRGB{
        linear_to_srgb_byte(c.r),
        linear_to_srgb_byte(c.g),
        linear_to_srgb_byte(c.b)
    };
}

LinearRGB blackbody_linear_rgb(double t_kelvin) noexcept {
    const double t = std::clamp(t_kelvin, 1400.0, 16000.0) / 100.0;
    double r = 1.0;
    double g = 1.0;
    double b = 1.0;
    if (t <= 66.0) {
        r = 1.0;
        g = std::clamp((99.4708025861 * std::log(t) - 161.1195681661) / 255.0, 0.0, 1.0);
        if (t <= 19.0) {
            b = 0.0;
        } else {
            b = std::clamp((138.5177312231 * std::log(t - 10.0) - 305.0447927307) / 255.0, 0.0, 1.0);
        }
    } else {
        r = std::clamp((329.698727446 * std::pow(t - 60.0, -0.1332047592)) / 255.0, 0.0, 1.0);
        g = std::clamp((288.1221695283 * std::pow(t - 60.0, -0.0755148492)) / 255.0, 0.0, 1.0);
        b = 1.0;
    }
    return LinearRGB{
        std::pow(r, 2.2),
        std::pow(g, 2.2),
        std::pow(b, 2.2)
    };
}

SkyDirection compute_asymptotic_sky_direction(
    const GeodesicState& final_state,
    const Metric& metric,
    bool backward_integration) {
    const Coordinates pos = final_state.position();
    const std::array<double, 4> p = final_state.momentum();
    const Matrix4 g_inv = metric.evaluate_inverse(pos);
    const double sign = backward_integration ? -1.0 : 1.0;

    std::array<double, 4> v_up{0.0, 0.0, 0.0, 0.0};
    for (std::size_t mu = 0; mu < 4; ++mu) {
        double sum = 0.0;
        for (std::size_t nu = 0; nu < 4; ++nu) {
            sum += g_inv(mu, nu) * p[nu];
        }
        v_up[mu] = sign * sum;
    }

    const double r = pos.r();
    const double theta = pos.theta();
    const double phi = pos.phi();
    const double sin_th = std::sin(theta);
    const double cos_th = std::cos(theta);
    const double sin_ph = std::sin(phi);
    const double cos_ph = std::cos(phi);

    const double vr = v_up[1];
    const double vth = r * v_up[2];
    const double vph = r * sin_th * v_up[3];

    double dx = vr * sin_th * cos_ph + vth * cos_th * cos_ph - vph * sin_ph;
    double dy = vr * sin_th * sin_ph + vth * cos_th * sin_ph + vph * cos_ph;
    double dz = vr * cos_th - vth * sin_th;

    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(len) || len <= 1e-15) {
        dx = sin_th * cos_ph;
        dy = sin_th * sin_ph;
        dz = cos_th;
    } else {
        dx /= len;
        dy /= len;
        dz /= len;
    }

    constexpr double two_pi = 2.0 * std::numbers::pi;
    const double theta_sky = std::acos(std::clamp(dz, -1.0, 1.0));
    double phi_sky = std::atan2(dy, dx);
    phi_sky = std::fmod(phi_sky, two_pi);
    if (phi_sky < 0.0) {
        phi_sky += two_pi;
    }
    if (phi_sky >= two_pi) {
        phi_sky -= two_pi;
    }

    return SkyDirection{dx, dy, dz, theta_sky, phi_sky};
}

LinearRGB lerp_rgb(const LinearRGB& a, const LinearRGB& b, double t) noexcept {
    const double w = std::clamp(t, 0.0, 1.0);
    return LinearRGB{
        a.r + w * (b.r - a.r),
        a.g + w * (b.g - a.g),
        a.b + w * (b.b - a.b)
    };
}

LinearRGB evaluate_grid_sky(double theta_sky, double phi_sky) noexcept {
    constexpr double half_pi = 0.5 * std::numbers::pi;
    constexpr double grid_step = std::numbers::pi / 12.0;

    const bool north = theta_sky < half_pi;
    const bool front = std::cos(phi_sky) >= 0.0;

    LinearRGB base;
    if (north && front) {
        base = {0.035, 0.065, 0.130};
    } else if (north && !front) {
        base = {0.055, 0.042, 0.115};
    } else if (!north && front) {
        base = {0.028, 0.075, 0.088};
    } else {
        base = {0.068, 0.040, 0.072};
    }

    const double d_theta = std::abs(std::remainder(theta_sky, grid_step));
    const double d_phi = std::sin(theta_sky) * std::abs(std::remainder(phi_sky, grid_step));
    const double d_line = std::min(d_theta, d_phi);
    const double t_grid = std::clamp(1.0 - d_line / 0.012, 0.0, 1.0);
    const double grid_alpha = t_grid * t_grid * (3.0 - 2.0 * t_grid);
    LinearRGB color = lerp_rgb(base, LinearRGB{0.68, 0.78, 0.92}, grid_alpha * 0.85);

    const double d_eq = std::abs(theta_sky - half_pi);
    if (d_eq < 0.015) {
        const double eq_alpha = std::clamp((0.015 - d_eq) / 0.005, 0.0, 1.0);
        color = lerp_rgb(color, LinearRGB{1.35, 0.92, 0.22}, eq_alpha);
    }
    return color;
}

std::uint64_t splitmix64(std::uint64_t x) noexcept {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

double hash_unit(std::uint64_t seed) noexcept {
    return static_cast<double>(seed >> 11) * (1.0 / 9007199254740992.0);
}

LinearRGB evaluate_stars_sky(const SkyDirection& sky) noexcept {
    // Deep dark-indigo space base
    LinearRGB color{0.0025, 0.0038, 0.0130};

    // Faint tilted galactic plane dust glow
    constexpr double gx = 0.420504;
    constexpr double gy = -0.340408;
    constexpr double gz = 0.841008;
    const double b_gal = sky.dx * gx + sky.dy * gy + sky.dz * gz;
    const double band = std::exp(-(b_gal * b_gal) / (2.0 * 0.14 * 0.14));
    const double core_mod =
        0.55 + 0.45 * std::max(0.0, 0.62 * sky.dx - 0.50 * sky.dy + 0.60 * sky.dz);
    const double filament_mod =
        0.82 + 0.18 * std::sin(7.0 * sky.dx + 5.0 * sky.dy - 3.0 * sky.dz);
    const double dust = band * core_mod * filament_mod;
    color.r += 0.022 * dust;
    color.g += 0.026 * dust;
    color.b += 0.052 * dust;

    // Deterministic multi-cell hashed star layers on (theta_sky, phi_sky)
    constexpr double two_pi = 2.0 * std::numbers::pi;
    struct StarLayer {
        int n_theta;
        double density;
        double base_radius;
        double brightness_scale;
        std::uint64_t salt;
    };
    constexpr std::array<StarLayer, 2> layers{{
        {90, 0.085, 0.105, 3.2, 0xA1B2C3D4E5F60718ULL},
        {190, 0.140, 0.085, 0.9, 0x55AA33CC77EE1199ULL}
    }};

    for (const auto& layer : layers) {
        const double fy_total = (sky.theta / std::numbers::pi) * static_cast<double>(layer.n_theta);
        const int iy = std::clamp(static_cast<int>(std::floor(fy_total)), 0, layer.n_theta - 1);
        const double theta_center =
            (static_cast<double>(iy) + 0.5) * std::numbers::pi / static_cast<double>(layer.n_theta);
        const int n_phi = std::max(
            1, static_cast<int>(std::lround(2.0 * static_cast<double>(layer.n_theta) * std::sin(theta_center))));
        const double fx_total = (sky.phi / two_pi) * static_cast<double>(n_phi);
        const int ix = ((static_cast<int>(std::floor(fx_total)) % n_phi) + n_phi) % n_phi;

        const double fx = fx_total - std::floor(fx_total);
        const double fy = fy_total - static_cast<double>(iy);

        const std::uint64_t cell_key =
            layer.salt ^ (static_cast<std::uint64_t>(iy) * 0x9E3779B185EBCA87ULL) ^
            (static_cast<std::uint64_t>(ix) * 0xC2B2AE3D27D4EB4FULL);

        const std::uint64_t h0 = splitmix64(cell_key);
        if (hash_unit(h0) >= layer.density) {
            continue;
        }

        const std::uint64_t h1 = splitmix64(h0);
        const std::uint64_t h2 = splitmix64(h1);
        const std::uint64_t h3 = splitmix64(h2);
        const std::uint64_t h4 = splitmix64(h3);

        const double cx = 0.25 + 0.50 * hash_unit(h1);
        const double cy = 0.25 + 0.50 * hash_unit(h2);
        const double dist = std::hypot(fx - cx, fy - cy);
        if (dist >= 0.24) {
            continue;
        }

        const double u_mag = hash_unit(h3);
        const double u_tint = hash_unit(h4);
        const double r_star = layer.base_radius * (0.65 + 0.65 * u_mag);
        const double falloff = std::exp(-(dist * dist) / (2.0 * r_star * r_star));
        const double mag = layer.brightness_scale * (0.20 + std::pow(u_mag, 3.0) * 1.40);

        LinearRGB tint;
        if (u_tint < 0.25) {
            tint = {1.0, 0.70, 0.40};
        } else if (u_tint < 0.68) {
            tint = {1.0, 0.96, 0.90};
        } else {
            tint = {0.70, 0.85, 1.0};
        }

        color.r += tint.r * mag * falloff;
        color.g += tint.g * mag * falloff;
        color.b += tint.b * mag * falloff;
    }

    return color;
}

} // namespace

Image Renderer::render(
    const Camera& camera, const Metric& metric, const RayTracer& ray_tracer,
    RenderStats* out_stats) const {
    const int width = camera.config().width;
    const int height = camera.config().height;
    Image image(width, height);

    unsigned int threads = config_.num_threads;
    if (threads == 0) {
        threads = std::max(1u, std::thread::hardware_concurrency());
    }
    threads = std::min(threads, static_cast<unsigned int>(height));

    const unsigned int aa = std::max(1u, config_.aa_samples);
    const double inv_samples = 1.0 / static_cast<double>(aa * aa);
    const double r_in = std::max(1e-6, ray_tracer.config().disk.r_in());
    const bool backward = ray_tracer.config().backward_integration;

    std::atomic<int> next_row{0};
    std::vector<RenderStats> thread_stats(threads);

    auto shade_ray = [&](const GeodesicState& ray, RenderStats& local,
                         ColorRGB* exact_ldr_out, bool* use_exact_ldr) -> LinearRGB {
        if (use_exact_ldr != nullptr) {
            *use_exact_ldr = false;
        }
        const RayResult res = ray_tracer.trace_ray(ray, metric);

        local.total_steps += res.steps;
        if (std::isfinite(res.max_hamiltonian_drift)) {
            local.max_hamiltonian_drift =
                std::max(local.max_hamiltonian_drift, res.max_hamiltonian_drift);
        }

        switch (res.outcome) {
            case RayOutcome::Captured:
                ++local.captured;
                if (exact_ldr_out != nullptr && use_exact_ldr != nullptr) {
                    *exact_ldr_out = config_.captured_color;
                    *use_exact_ldr = true;
                }
                return srgb_to_linear(config_.captured_color);
            case RayOutcome::Escaped:
                ++local.escaped;
                if (config_.background_mode == BackgroundMode::Flat) {
                    if (exact_ldr_out != nullptr && use_exact_ldr != nullptr) {
                        *exact_ldr_out = config_.escaped_color;
                        *use_exact_ldr = true;
                    }
                    return srgb_to_linear(config_.escaped_color);
                } else {
                    const SkyDirection sky =
                        compute_asymptotic_sky_direction(res.final_state, metric, backward);
                    if (config_.background_mode == BackgroundMode::Grid) {
                        return evaluate_grid_sky(sky.theta, sky.phi);
                    }
                    return evaluate_stars_sky(sky);
                }
            case RayOutcome::DiskIntersection: {
                const double intensity = res.disk_intersection.intensity;
                const double g = res.disk_intersection.frequency_shift;
                const double r_cross = res.disk_intersection.r;
                if (!std::isfinite(intensity) || !std::isfinite(g) || !std::isfinite(r_cross)) {
                    ++local.numerical_failures;
                    if (exact_ldr_out != nullptr && use_exact_ldr != nullptr) {
                        *exact_ldr_out = config_.failure_color;
                        *use_exact_ldr = true;
                    }
                    return srgb_to_linear(config_.failure_color);
                }
                ++local.disk_intersections;
                const double temp_kelvin = std::clamp(
                    1600.0 + 5200.0 * g * std::pow(r_in / std::max(r_in, r_cross), 0.25),
                    1400.0, 16000.0);
                const LinearRGB bb = blackbody_linear_rgb(temp_kelvin);
                return bb * (2.4 * std::max(0.0, intensity));
            }
            case RayOutcome::MaximumSteps:
                ++local.max_steps;
                if (exact_ldr_out != nullptr && use_exact_ldr != nullptr) {
                    *exact_ldr_out = config_.max_steps_color;
                    *use_exact_ldr = true;
                }
                return srgb_to_linear(config_.max_steps_color);
            case RayOutcome::NumericalFailure:
            default:
                ++local.numerical_failures;
                if (exact_ldr_out != nullptr && use_exact_ldr != nullptr) {
                    *exact_ldr_out = config_.failure_color;
                    *use_exact_ldr = true;
                }
                return srgb_to_linear(config_.failure_color);
        }
    };

    auto render_worker = [&](unsigned int thread_idx) {
        RenderStats& local = thread_stats[thread_idx];
        while (true) {
            const int y = next_row.fetch_add(1, std::memory_order_relaxed);
            if (y >= height) {
                break;
            }
            for (int x = 0; x < width; ++x) {
                ColorRGB color;
                if (aa == 1) {
                    bool use_exact_ldr = false;
                    ColorRGB exact_ldr{};
                    const GeodesicState ray = camera.generate_ray(x, y);
                    const LinearRGB lin = shade_ray(ray, local, &exact_ldr, &use_exact_ldr);
                    color = use_exact_ldr ? exact_ldr : encode_linear_srgb(lin);
                } else {
                    LinearRGB accum{};
                    for (unsigned int sy = 0; sy < aa; ++sy) {
                        const double py =
                            static_cast<double>(y) + (static_cast<double>(sy) + 0.5) / static_cast<double>(aa);
                        for (unsigned int sx = 0; sx < aa; ++sx) {
                            const double px =
                                static_cast<double>(x) + (static_cast<double>(sx) + 0.5) / static_cast<double>(aa);
                            const GeodesicState ray = camera.generate_ray(px, py);
                            accum += shade_ray(ray, local, nullptr, nullptr);
                        }
                    }
                    color = encode_linear_srgb(accum * inv_samples);
                }
                image.set_pixel(x, y, color);
            }
        }
    };

    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (unsigned int t = 0; t < threads; ++t) {
        workers.emplace_back(render_worker, t);
    }

    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    if (out_stats != nullptr) {
        RenderStats merged;
        for (const auto& s : thread_stats) {
            merged.captured += s.captured;
            merged.escaped += s.escaped;
            merged.disk_intersections += s.disk_intersections;
            merged.max_steps += s.max_steps;
            merged.numerical_failures += s.numerical_failures;
            merged.total_steps += s.total_steps;
            merged.max_hamiltonian_drift =
                std::max(merged.max_hamiltonian_drift, s.max_hamiltonian_drift);
        }
        *out_stats = merged;
    }

    return image;
}

}
