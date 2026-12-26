// Run command-line detection, calibration and undistortion, then write images and a report.

#include "CalibrationContracts.hpp"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace
{
namespace fs = std::filesystem;

struct Options
{
    camcalib::CalibrationConfig config;
    camcalib::UndistortOptions preview;
    fs::path inputDirectory;
    fs::path outputDirectory;
};

template <class T> T parseNumber(const fs::path &argument)
{
    std::istringstream input(argument.u8string());
    input.imbue(std::locale::classic());
    T value{};
    if (!(input >> value) || input.peek() != std::char_traits<char>::eof())
    {
        throw std::runtime_error("Invalid numeric argument: " + argument.u8string());
    }
    return value;
}

Options parseOptions(const std::vector<fs::path> &args)
{
    Options options;
    const auto model = args[1].u8string();
    if (model != "pinhole" && model != "fisheye")
    {
        throw std::runtime_error("Model must be pinhole or fisheye");
    }
    options.config.model =
        model == "pinhole" ? camcalib::LensModel::Pinhole : camcalib::LensModel::Fisheye;
    options.config.innerCols = parseNumber<int>(args[2]);
    options.config.innerRows = parseNumber<int>(args[3]);
    options.config.squareSize = parseNumber<double>(args[4]);
    const auto unit = args[5].u8string();
    if (unit == "mm")
    {
        options.config.unit = camcalib::LengthUnit::Millimeter;
    }
    else if (unit == "cm")
    {
        options.config.unit = camcalib::LengthUnit::Centimeter;
    }
    else if (unit == "m")
    {
        options.config.unit = camcalib::LengthUnit::Meter;
    }
    else
    {
        throw std::runtime_error("Unit must be mm, cm or m");
    }
    if (options.config.innerCols < 3 || options.config.innerRows < 3 ||
        !std::isfinite(options.config.squareSize) || options.config.squareSize <= 0.0)
    {
        throw std::runtime_error(
            "Board rows/columns must be >=3 and square size must be finite and positive");
    }
    if (args.size() >= 9)
    {
        options.preview.fieldOfView = parseNumber<double>(args[8]);
    }
    if (args.size() == 10)
    {
        if (args[9] != "low" && args[9] != "high")
            throw std::runtime_error("Detection level must be low or high");
        options.config.highDistortion = args[9] == "high";
    }
    if (!std::isfinite(options.preview.fieldOfView) || options.preview.fieldOfView < 0.0 ||
        options.preview.fieldOfView > 1.0)
    {
        throw std::runtime_error("Field of view must be finite and within [0,1]");
    }
    options.inputDirectory = args[6];
    options.outputDirectory = args[7];
    if (!fs::is_directory(options.inputDirectory))
    {
        throw std::runtime_error("Input directory does not exist");
    }
    // Require a new output directory to protect source images and previous results.
    if (fs::exists(options.outputDirectory))
    {
        throw std::runtime_error("Output directory must not already exist");
    }
    return options;
}

cv::Mat readImage(const fs::path &path)
{
    // Decode bytes read via filesystem paths to support Unicode paths on Windows.
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("Cannot open image");
    }
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), {});
    auto image = cv::imdecode(bytes, cv::IMREAD_COLOR);
    if (image.empty())
    {
        throw std::runtime_error("Cannot decode image");
    }
    return image;
}

void writePng(const fs::path &path, const cv::Mat &image)
{
    std::vector<unsigned char> bytes;
    if (!cv::imencode(".png", image, bytes))
    {
        throw std::runtime_error("PNG encoding failed");
    }
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output)
    {
        throw std::runtime_error("Cannot write PNG: " + path.u8string());
    }
}

template <class T> T valueOrThrow(camcalib::Outcome<T> outcome)
{
    if (const auto *error = std::get_if<camcalib::OperationError>(&outcome))
    {
        throw std::runtime_error(error->message + " " + error->detail);
    }
    return std::get<T>(std::move(outcome));
}

int run(const std::vector<fs::path> &args)
{
    if (args.size() == 2 && args[1] == "--help")
    {
        std::cout << "Usage: calibration_cli <pinhole|fisheye> <cols> <rows> <square-size> "
                     "<mm|cm|m> <input-directory> <new-output-directory> [field-of-view:0..1] "
                     "[low|high]\n";
        return 0;
    }
    if (args.size() != 8 && args.size() != 9 && args.size() != 10)
    {
        std::cerr << "Invalid arguments. Use calibration_cli --help\n";
        return 2;
    }

    try
    {
        const auto options = parseOptions(args);
        auto engine = camcalib::makeCalibrationEngine();
        std::vector<fs::path> paths;
        for (const auto &entry : fs::directory_iterator(options.inputDirectory))
        {
            auto extension = entry.path().extension().u8string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (entry.is_regular_file() &&
                (extension == ".jpg" || extension == ".jpeg" || extension == ".png" ||
                 extension == ".bmp" || extension == ".tif" || extension == ".tiff"))
            {
                paths.push_back(entry.path());
            }
        }
        std::sort(paths.begin(), paths.end());
        std::vector<camcalib::CalibrationView> views;
        std::vector<cv::Mat> images;
        std::vector<fs::path> acceptedPaths;
        std::vector<std::string> rejected;
        for (std::size_t i = 0; i < paths.size(); ++i)
        {
            try
            {
                auto image = readImage(paths[i]);
                auto detection = valueOrThrow(
                    engine->detect("image-" + std::to_string(i + 1), image, options.config));
                views.push_back(
                    {detection.imageId, detection.imageSize, std::move(detection.corners)});
                // Keep the exact images used for detection rather than reopening mutable files.
                images.push_back(std::move(image));
                acceptedPaths.push_back(paths[i]);
            }
            catch (const std::exception &error)
            {
                rejected.push_back(paths[i].filename().u8string() + ": " + error.what());
                std::cerr << "Skipped " << rejected.back() << '\n';
            }
        }
        std::cout << "Detected " << views.size() << '/' << paths.size() << " images\n";
        // Let the engine reject insufficient views and mixed resolutions explicitly.
        const auto solution = valueOrThrow(engine->calibrate(views, options.config));
        std::ostringstream summary;
        summary.imbue(std::locale::classic());
        summary << std::setprecision(17)
                << "Example summary (not the application's calibration export format)\n"
                << "model=" << args[1].u8string() << " image=" << solution.imageSize.width << 'x'
                << solution.imageSize.height << " accepted=" << views.size()
                << " skipped=" << rejected.size() << "\nboard=" << options.config.innerCols << 'x'
                << options.config.innerRows << " square=" << options.config.squareSize << ' '
                << args[5].u8string() << "\nfield_of_view=" << options.preview.fieldOfView
                << "\nOpenCV RMS (fitting data, px)=" << solution.openCvRmsPx
                << "\nK=" << cv::Mat(solution.K) << "\nD=" << cv::Mat(solution.D) << '\n';
        for (const auto &failure : rejected)
        {
            summary << "skipped: " << failure << '\n';
        }

        const auto parent = options.outputDirectory.parent_path();
        if (!parent.empty())
        {
            fs::create_directories(parent);
        }
        if (!fs::create_directory(options.outputDirectory))
        {
            throw std::runtime_error("Cannot create a new output directory");
        }
        for (std::size_t i = 0; i < images.size(); ++i)
        {
            const auto preview =
                valueOrThrow(engine->undistort(images[i], solution, options.preview));
            // Independent line fits on measured corners evaluate straightening, rather
            // than inferring image quality from calibration training RMS alone.
            if (options.config.pattern == camcalib::PatternType::Checkerboard)
            {
                // Fit each row and column independently. The cross product with the
                // unit line direction gives a perpendicular distance in image pixels.
                auto lineRms = [&](const std::vector<cv::Point2f> &points) {
                    double sum = 0;
                    int count = 0;
                    for (int direction = 0; direction < 2; ++direction)
                    {
                        int lines = direction ? options.config.innerCols : options.config.innerRows;
                        int length =
                            direction ? options.config.innerRows : options.config.innerCols;
                        for (int line = 0; line < lines; ++line)
                        {
                            std::vector<cv::Point2f> row;
                            for (int j = 0; j < length; ++j)
                                row.push_back(
                                    points[direction ? j * options.config.innerCols + line
                                                     : line * options.config.innerCols + j]);
                            cv::Vec4f fit;
                            cv::fitLine(row, fit, cv::DIST_L2, 0, 0.01, 0.01);
                            for (auto p : row)
                            {
                                double distance = (p.x - fit[2]) * fit[1] - (p.y - fit[3]) * fit[0];
                                sum += distance * distance;
                                ++count;
                            }
                        }
                    }
                    return std::sqrt(sum / count);
                };
                std::vector<cv::Point2f> straight;
                if (options.config.model == camcalib::LensModel::Fisheye)
                    cv::fisheye::undistortPoints(solution.views[i].observed, straight, solution.K,
                                                 cv::Mat(solution.D, true), cv::Matx33d::eye(),
                                                 preview.newK);
                else
                    cv::undistortPoints(solution.views[i].observed, straight, solution.K,
                                        cv::Mat(solution.D, true), cv::Matx33d::eye(),
                                        preview.newK);
                summary << "corner-line RMS source/output (px)="
                        << lineRms(solution.views[i].observed) << " / " << lineRms(straight)
                        << '\n';
            }
            const auto fileName = solution.views[i].imageId + "-undistorted.png";
            writePng(options.outputDirectory / fileName, preview.image);
            summary << solution.views[i].imageId
                    << " source=" << acceptedPaths[i].filename().u8string()
                    << " output=" << fileName << "\nrvec=" << solution.views[i].rvec
                    << " tvec_mm=" << solution.views[i].tvecMm << "\nnewK=" << cv::Mat(preview.newK)
                    << '\n';
        }
        // This is a human-readable example report; application exporters own YAML/CSV.
        std::ofstream report(options.outputDirectory / "summary.txt", std::ios::binary);
        report << summary.str();
        report.close();
        if (!report)
        {
            throw std::runtime_error("Cannot write summary.txt");
        }
        std::cout << summary.str() << "Completed: " << options.outputDirectory.u8string() << '\n';
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr
            << "Calibration example failed: " << error.what()
            << "\nIf output writing had started, inspect the new directory for partial files.\n";
        return 1;
    }
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
{
    return run(std::vector<fs::path>(argv, argv + argc));
}
#else
int main(int argc, char **argv)
{
    std::vector<fs::path> args;
    for (int i = 0; i < argc; ++i)
    {
        args.push_back(fs::u8path(argv[i]));
    }
    return run(args);
}
#endif
