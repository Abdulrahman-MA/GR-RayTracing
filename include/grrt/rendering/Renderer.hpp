#pragma once

#include <cstddef>
#include <cstdint>
#include "grrt/camera/Camera.hpp"
#include "grrt/metrics/Metric.hpp"
#include "grrt/raytracing/RayTracer.hpp"
#include "grrt/rendering/Image.hpp"

namespace grrt {

enum class BackgroundMode : std::uint8_t {
    Flat = 0,
    Stars = 1,
    Grid = 2
};

struct RenderConfig {
    ColorRGB captured_color{0, 0, 0};
    ColorRGB escaped_color{25, 35, 65};
    ColorRGB failure_color{220, 30, 30};
    ColorRGB max_steps_color{200, 180, 20};
    BackgroundMode background_mode{BackgroundMode::Flat};
    unsigned int aa_samples{1};
    unsigned int num_threads{0};
};

struct RenderStats {
    std::size_t captured{0};
    std::size_t escaped{0};
    std::size_t disk_intersections{0};
    std::size_t max_steps{0};
    std::size_t numerical_failures{0};
    std::size_t total_steps{0};
    double max_hamiltonian_drift{0.0};
};

class Renderer {
public:
    explicit Renderer(RenderConfig config = {}) noexcept : config_(config) {}

    [[nodiscard]] Image render(
        const Camera& camera, const Metric& metric, const RayTracer& ray_tracer,
        RenderStats* out_stats = nullptr) const;

    [[nodiscard]] const RenderConfig& config() const noexcept { return config_; }
    void set_config(const RenderConfig& config) noexcept { config_ = config; }

private:
    RenderConfig config_;
};

}
