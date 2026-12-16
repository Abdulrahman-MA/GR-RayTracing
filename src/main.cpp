#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include "grrt/camera/Camera.hpp"
#include "grrt/metrics/KerrMetric.hpp"
#include "grrt/metrics/SchwarzschildMetric.hpp"
#include "grrt/objects/AccretionDisk.hpp"
#include "grrt/raytracing/RayTracer.hpp"
#include "grrt/rendering/Renderer.hpp"

namespace {

void print_usage(const char* prog) {
    std::cout << "Usage: " << prog << " [schwarzschild|kerr] [options]\n"
              << "Options:\n"
              << "  --metric <schwarzschild|kerr>  Spacetime metric (default: schwarzschild)\n"
              << "  --spin <a>                     Kerr dimensionless spin a/M (default: 0.9 for kerr)\n"
              << "  --r <r_obs>                    Observer Boyer-Lindquist radius (default: 40.0)\n"
              << "  --inclination <rad>            Observer polar angle theta in rad (default: 1.48)\n"
              << "  --fov <rad>                    Vertical field of view in rad (default: 0.35)\n"
              << "  --width <w>                    Image width in pixels (default: 256)\n"
              << "  --height <h>                   Image height in pixels (default: 256)\n"
              << "  --tol <tol>                    Integrator abs/rel tolerance (default: 1e-7)\n"
              << "  --disk                         Enable thin relativistic accretion disk (r_out = 20M)\n"
              << "  --out <filepath>               Output PPM filepath\n"
              << "  -h, --help                     Show this help message\n";
}

bool parse_double(const std::string& text, double& out) {
    try {
        std::size_t pos = 0;
        const double val = std::stod(text, &pos);
        if (pos != text.size() || !std::isfinite(val)) {
            return false;
        }
        out = val;
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_int(const std::string& text, int& out) {
    try {
        std::size_t pos = 0;
        const int val = std::stoi(text, &pos);
        if (pos != text.size()) {
            return false;
        }
        out = val;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

int main(int argc, char* argv[]) {
    std::string metric_name = "schwarzschild";
    double spin = 0.0;
    bool spin_set = false;
    double r_obs = 40.0;
    double inclination = 1.48;
    double fov = 0.35;
    int width = 256;
    int height = 256;
    double tol = 1e-7;
    bool enable_disk = false;
    std::string output_filename;

    int arg_idx = 1;
    if (argc > 1 && argv[1][0] != '-') {
        const std::string positional = argv[1];
        if (positional == "schwarzschild" || positional == "kerr") {
            metric_name = positional;
            arg_idx = 2;
        } else {
            std::cerr << "Unknown positional mode '" << positional
                      << "' (expected 'schwarzschild' or 'kerr').\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    auto require_value = [&](int& i, const std::string& flag) -> const char* {
        if (i + 1 >= argc) {
            std::cerr << "Missing value for " << flag << "\n";
            return nullptr;
        }
        return argv[++i];
    };

    for (int i = arg_idx; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--metric") {
            const char* val = require_value(i, arg);
            if (!val) return 1;
            metric_name = val;
            if (metric_name != "schwarzschild" && metric_name != "kerr") {
                std::cerr << "Invalid --metric '" << metric_name
                          << "' (expected 'schwarzschild' or 'kerr').\n";
                return 1;
            }
        } else if (arg == "--spin") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, spin)) {
                std::cerr << "Invalid --spin value\n";
                return 1;
            }
            spin_set = true;
        } else if (arg == "--r") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, r_obs)) {
                std::cerr << "Invalid --r value\n";
                return 1;
            }
        } else if (arg == "--inclination") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, inclination)) {
                std::cerr << "Invalid --inclination value\n";
                return 1;
            }
        } else if (arg == "--fov") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, fov)) {
                std::cerr << "Invalid --fov value\n";
                return 1;
            }
        } else if (arg == "--width") {
            const char* val = require_value(i, arg);
            if (!val || !parse_int(val, width)) {
                std::cerr << "Invalid --width value\n";
                return 1;
            }
        } else if (arg == "--height") {
            const char* val = require_value(i, arg);
            if (!val || !parse_int(val, height)) {
                std::cerr << "Invalid --height value\n";
                return 1;
            }
        } else if (arg == "--tol") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, tol) || tol <= 0.0) {
                std::cerr << "Invalid --tol value (must be > 0)\n";
                return 1;
            }
        } else if (arg == "--disk") {
            enable_disk = true;
        } else if (arg == "--out") {
            const char* val = require_value(i, arg);
            if (!val) return 1;
            output_filename = val;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    if (metric_name == "kerr" && !spin_set) {
        spin = 0.9;
    } else if (metric_name == "schwarzschild" && spin_set && spin != 0.0) {
        std::cerr << "Non-zero --spin requires --metric kerr.\n";
        return 1;
    }

    if (output_filename.empty()) {
        output_filename = (metric_name == "kerr")
            ? "results/images/kerr_shadow.ppm"
            : "results/images/schwarzschild_shadow.ppm";
    }

    const std::filesystem::path out_path(output_filename);
    if (out_path.has_parent_path()) {
        std::filesystem::create_directories(out_path.parent_path());
    }

    try {
        std::unique_ptr<grrt::Metric> metric;
        if (metric_name == "kerr") {
            metric = std::make_unique<grrt::KerrMetric>(1.0, spin);
            std::cout << "Rendering Kerr black hole (M=1.0, a=" << spin << ")...\n";
        } else {
            metric = std::make_unique<grrt::SchwarzschildMetric>(1.0);
            std::cout << "Rendering Schwarzschild black hole (M=1.0)...\n";
        }

        grrt::CameraConfig cam_config;
        cam_config.width = width;
        cam_config.height = height;
        cam_config.fov_radians = fov;
        cam_config.position = grrt::Coordinates(0.0, r_obs, inclination, 0.0);

        const grrt::Camera camera(*metric, cam_config);

        grrt::RayTracerConfig tracer_config;
        tracer_config.escape_radius = std::max(80.0, 2.0 * r_obs);
        tracer_config.capture_margin = 0.05;
        tracer_config.integrator_config.abs_tol = tol;
        tracer_config.integrator_config.rel_tol = tol;
        tracer_config.integrator_config.initial_step_size = 0.05;
        tracer_config.integrator_config.min_step_size = 1e-5;
        tracer_config.integrator_config.max_step_size = 0.5;
        tracer_config.integrator_config.max_steps = 10000;

        if (enable_disk) {
            const double effective_spin = (metric_name == "kerr") ? spin : 0.0;
            const double r_in = grrt::AccretionDisk::kerr_prograde_isco(1.0, effective_spin);
            tracer_config.disk = grrt::AccretionDisk(r_in, 20.0, true);
        }

        const grrt::RayTracer ray_tracer(tracer_config);
        const grrt::Renderer renderer;
        grrt::RenderStats stats;

        const auto start_time = std::chrono::high_resolution_clock::now();
        const grrt::Image image = renderer.render(camera, *metric, ray_tracer, &stats);
        const auto end_time = std::chrono::high_resolution_clock::now();

        const std::chrono::duration<double> elapsed = end_time - start_time;

        std::cout << "RenderStats:\n"
                  << "  Captured:          " << stats.captured << "\n"
                  << "  Escaped:           " << stats.escaped << "\n"
                  << "  Disk:              " << stats.disk_intersections << "\n"
                  << "  MaxSteps:          " << stats.max_steps << "\n"
                  << "  NumericalFailures: " << stats.numerical_failures << "\n"
                  << "  Max |H| drift:     " << stats.max_hamiltonian_drift << "\n"
                  << "  Elapsed:           " << elapsed.count() << " s\n";

        if (image.write_ppm(output_filename)) {
            std::cout << "Saved image to: " << output_filename << "\n";
        } else {
            std::cerr << "Failed to save image to: " << output_filename << "\n";
            return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }

    return 0;
}
