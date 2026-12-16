#include "grrt/rendering/Renderer.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

namespace grrt {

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

    std::atomic<int> next_row{0};
    std::vector<RenderStats> thread_stats(threads);

    auto render_worker = [&](unsigned int thread_idx) {
        RenderStats& local = thread_stats[thread_idx];
        while (true) {
            const int y = next_row.fetch_add(1, std::memory_order_relaxed);
            if (y >= height) {
                break;
            }
            for (int x = 0; x < width; ++x) {
                const GeodesicState ray = camera.generate_ray(x, y);
                const RayResult res = ray_tracer.trace_ray(ray, metric);

                local.total_steps += res.steps;
                if (std::isfinite(res.max_hamiltonian_drift)) {
                    local.max_hamiltonian_drift =
                        std::max(local.max_hamiltonian_drift, res.max_hamiltonian_drift);
                }

                ColorRGB color = config_.failure_color;
                switch (res.outcome) {
                    case RayOutcome::Captured:
                        ++local.captured;
                        color = config_.captured_color;
                        break;
                    case RayOutcome::Escaped:
                        ++local.escaped;
                        color = config_.escaped_color;
                        break;
                    case RayOutcome::DiskIntersection: {
                        const double raw = res.disk_intersection.intensity;
                        if (!std::isfinite(raw)) {
                            ++local.numerical_failures;
                            color = config_.failure_color;
                        } else {
                            ++local.disk_intersections;
                            const double non_neg = std::max(0.0, raw);
                            const double mapped = non_neg / (1.0 + non_neg);
                            const double scaled = std::clamp(mapped * 255.0, 0.0, 255.0);
                            const auto byte_val = static_cast<std::uint8_t>(scaled);
                            color = ColorRGB{
                                byte_val,
                                static_cast<std::uint8_t>(scaled * 0.7),
                                static_cast<std::uint8_t>(scaled * 0.2)
                            };
                        }
                        break;
                    }
                    case RayOutcome::MaximumSteps:
                        ++local.max_steps;
                        color = config_.max_steps_color;
                        break;
                    case RayOutcome::NumericalFailure:
                    default:
                        ++local.numerical_failures;
                        color = config_.failure_color;
                        break;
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
