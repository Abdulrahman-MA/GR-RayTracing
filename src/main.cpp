#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>
#include "grrt/camera/Camera.hpp"
#include "grrt/geodesics/HamiltonianSystem.hpp"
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
              << "  --disk                         Enable thin relativistic accretion disk\n"
              << "  --r-in <val>                   Accretion disk inner radius (default: Kerr prograde ISCO)\n"
              << "  --r-out <val>                  Accretion disk outer radius (default: 20.0)\n"
              << "  --bg <flat|stars|grid>         Celestial sky background mode (default: flat)\n"
              << "  --aa <N>                       Supersampling anti-aliasing N x N, 1..8 (default: 1)\n"
              << "  --out <filepath>               Output PPM filepath\n"
              << "  --export-ray <csv_path>        Export single forward equatorial ray trajectory CSV\n"
              << "  --ray-b <b>                    Impact parameter b = L_z/E for --export-ray (default: 10.0)\n"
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

const char* outcome_to_string(grrt::RayOutcome outcome) noexcept {
    switch (outcome) {
        case grrt::RayOutcome::Captured:
            return "Captured";
        case grrt::RayOutcome::Escaped:
            return "Escaped";
        case grrt::RayOutcome::DiskIntersection:
            return "DiskIntersection";
        case grrt::RayOutcome::MaximumSteps:
            return "MaximumSteps";
        case grrt::RayOutcome::NumericalFailure:
        default:
            return "NumericalFailure";
    }
}

} // namespace

int main(int argc, char* argv[]) {
    std::string metric_name = "schwarzschild";
    double spin = 0.0;
    bool spin_set = false;
    double r_obs = 40.0;
    bool r_set = false;
    double inclination = 1.48;
    double fov = 0.35;
    bool fov_set = false;
    int width = 256;
    int height = 256;
    double tol = 1e-7;
    bool enable_disk = false;
    double r_in = 0.0;
    bool r_in_set = false;
    double r_out = 20.0;
    grrt::BackgroundMode bg_mode = grrt::BackgroundMode::Flat;
    int aa_samples = 1;
    std::string output_filename;
    std::string export_ray_path;
    double ray_b = 10.0;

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
            if (!val || !parse_double(val, r_obs) || r_obs <= 0.0) {
                std::cerr << "Invalid --r value (must be > 0)\n";
                return 1;
            }
            r_set = true;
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
            fov_set = true;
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
        } else if (arg == "--r-in") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, r_in) || r_in <= 0.0) {
                std::cerr << "Invalid --r-in value (must be > 0)\n";
                return 1;
            }
            r_in_set = true;
        } else if (arg == "--r-out") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, r_out) || r_out <= 0.0) {
                std::cerr << "Invalid --r-out value (must be > 0)\n";
                return 1;
            }
        } else if (arg == "--bg") {
            const char* val = require_value(i, arg);
            if (!val) return 1;
            const std::string bg_str(val);
            if (bg_str == "flat") {
                bg_mode = grrt::BackgroundMode::Flat;
            } else if (bg_str == "stars") {
                bg_mode = grrt::BackgroundMode::Stars;
            } else if (bg_str == "grid") {
                bg_mode = grrt::BackgroundMode::Grid;
            } else {
                std::cerr << "Invalid --bg '" << bg_str
                          << "' (expected 'flat', 'stars', or 'grid').\n";
                return 1;
            }
        } else if (arg == "--aa") {
            const char* val = require_value(i, arg);
            if (!val || !parse_int(val, aa_samples) || aa_samples < 1 || aa_samples > 8) {
                std::cerr << "Invalid --aa value (must be integer in 1..8)\n";
                return 1;
            }
        } else if (arg == "--out") {
            const char* val = require_value(i, arg);
            if (!val) return 1;
            output_filename = val;
        } else if (arg == "--export-ray") {
            const char* val = require_value(i, arg);
            if (!val || std::string(val).empty()) {
                std::cerr << "Invalid --export-ray path\n";
                return 1;
            }
            export_ray_path = val;
        } else if (arg == "--ray-b") {
            const char* val = require_value(i, arg);
            if (!val || !parse_double(val, ray_b)) {
                std::cerr << "Invalid --ray-b value\n";
                return 1;
            }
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

    try {
        std::unique_ptr<grrt::Metric> metric;
        if (metric_name == "kerr") {
            metric = std::make_unique<grrt::KerrMetric>(1.0, spin);
        } else {
            metric = std::make_unique<grrt::SchwarzschildMetric>(1.0);
        }

        if (!export_ray_path.empty()) {
            if (r_obs <= metric->horizon_radius()) {
                std::cerr << "Observer radius --r (" << r_obs
                          << ") must exceed horizon radius (" << metric->horizon_radius() << ").\n";
                return 1;
            }

            constexpr double theta = std::numbers::pi * 0.5;
            constexpr double phi = 0.0;
            constexpr double pt = -1.0;
            constexpr double ptheta = 0.0;
            const double pphi = ray_b;

            const grrt::Coordinates pos(0.0, r_obs, theta, phi);
            const grrt::Matrix4 g_inv = metric->evaluate_inverse(pos);
            if (!std::isfinite(g_inv(1, 1)) || g_inv(1, 1) <= 0.0) {
                std::cerr << "Invalid radial inverse metric component g^{rr} at r=" << r_obs << ".\n";
                return 1;
            }

            const double radial_num = -(g_inv(0, 0) * pt * pt +
                                        2.0 * g_inv(0, 3) * pt * pphi +
                                        g_inv(3, 3) * pphi * pphi);
            const double pr_sq = radial_num / g_inv(1, 1);
            if (!std::isfinite(pr_sq) || pr_sq <= 0.0) {
                std::cerr << "Turning point / non-ingoing ray at r=" << r_obs
                          << ", b=" << ray_b << " (pr^2 = " << pr_sq << " <= 0).\n";
                return 1;
            }
            const double pr = -std::sqrt(pr_sq);
            const grrt::GeodesicState initial_state(0.0, r_obs, theta, phi, pt, pr, ptheta, pphi);

            grrt::RayTracerConfig tracer_config;
            tracer_config.backward_integration = false;
            tracer_config.escape_radius = r_obs + 0.01;
            tracer_config.capture_margin = 0.05;
            tracer_config.integrator_config.abs_tol = tol;
            tracer_config.integrator_config.rel_tol = tol;
            tracer_config.integrator_config.initial_step_size = 0.02;
            tracer_config.integrator_config.min_step_size = 1e-5;
            tracer_config.integrator_config.max_step_size = 0.5;
            tracer_config.integrator_config.max_steps = 50000;

            const grrt::RayTracer ray_tracer(tracer_config);
            std::vector<grrt::GeodesicState> trajectory;
            const grrt::RayResult res = ray_tracer.trace_ray(initial_state, *metric, &trajectory);

            const std::filesystem::path csv_path(export_ray_path);
            if (csv_path.has_parent_path()) {
                std::filesystem::create_directories(csv_path.parent_path());
            }

            std::ofstream csv(csv_path);
            if (!csv) {
                std::cerr << "Failed to open CSV output path: " << export_ray_path << "\n";
                return 1;
            }

            const grrt::HamiltonianSystem ham_sys(*metric, false);
            csv << "step,t,r,theta,phi,pt,pr,ptheta,pphi,H\n";
            csv << std::setprecision(15);
            for (std::size_t step = 0; step < trajectory.size(); ++step) {
                const auto& st = trajectory[step];
                const double h = ham_sys.evaluate_hamiltonian(st);
                csv << step << ","
                    << st.t() << ","
                    << st.r() << ","
                    << st.theta() << ","
                    << st.phi() << ","
                    << st.p_t() << ","
                    << st.p_r() << ","
                    << st.p_theta() << ","
                    << st.p_phi() << ","
                    << h << "\n";
            }

            if (!csv.good()) {
                std::cerr << "Failed writing CSV trajectory to: " << export_ray_path << "\n";
                return 1;
            }

            std::cout << std::setprecision(15)
                      << "Exported ray trajectory to: " << export_ray_path << "\n"
                      << "  Outcome:       " << outcome_to_string(res.outcome) << "\n"
                      << "  Steps:         " << res.steps << "\n"
                      << "  Final r:       " << res.final_state.r() << "\n"
                      << "  Final phi:     " << res.final_state.phi() << "\n"
                      << "  Max |H| drift: " << res.max_hamiltonian_drift << "\n";
            return 0;
        }

        const double effective_spin = (metric_name == "kerr") ? spin : 0.0;
        if (!r_in_set) {
            r_in = grrt::AccretionDisk::kerr_prograde_isco(1.0, effective_spin);
        }
        if (enable_disk && r_out <= r_in) {
            std::cerr << "Invalid disk radii: --r-out (" << r_out
                      << ") must exceed r_in (" << r_in << ").\n";
            return 1;
        }

        if (enable_disk && !fov_set) {
            if (!r_set && r_obs < r_out * 2.5) {
                r_obs = r_out * 2.5;
            }
            fov = std::clamp(
                2.0 * std::atan((1.15 * r_out) / std::sqrt(std::max(1.0, r_obs * r_obs - r_out * r_out))),
                0.2, 2.2);
            std::cout << "Auto-framed camera: r_obs=" << r_obs << ", fov=" << fov << " rad\n";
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

        if (metric_name == "kerr") {
            std::cout << "Rendering Kerr black hole (M=1.0, a=" << spin << ")...\n";
        } else {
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
            tracer_config.disk = grrt::AccretionDisk(r_in, r_out, true);
        }

        grrt::RenderConfig render_config;
        render_config.background_mode = bg_mode;
        render_config.aa_samples = static_cast<unsigned int>(aa_samples);

        const grrt::RayTracer ray_tracer(tracer_config);
        const grrt::Renderer renderer(render_config);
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
