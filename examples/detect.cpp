// Detect calibration-board corners in an input image and print their pixel coordinates.

#include "CalibrationContracts.hpp"

#include <opencv2/imgcodecs.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

int run(const std::filesystem::path &path)
{
    try
    {
        // Read bytes through filesystem paths before decoding to support Unicode on Windows.
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            std::cerr << "ImageReadFailed: cannot open input\n";
            return 2;
        }

        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), {});
        auto image = cv::imdecode(bytes, cv::IMREAD_COLOR);
        auto engine = camcalib::makeCalibrationEngine();

        camcalib::CalibrationConfig
            config; // Default 9x6 inner corners; physical spacing is not required for detection.
        auto result = engine->detect("cli-image", image, config);
        if (auto *e = std::get_if<camcalib::OperationError>(&result))
        {
            std::cerr << "Detection error " << static_cast<int>(e->code) << ": " << e->message
                      << '\n';
            return 1;
        }

        const auto &detected = std::get<camcalib::DetectionResult>(result);
        std::cout << detected.imageId << ' ' << detected.imageSize.width << 'x'
                  << detected.imageSize.height << " corners=" << detected.corners.size() << '\n';

        // Print original-image pixel coordinates in detector order; this example only detects.
        for (std::size_t i = 0; i < detected.corners.size(); ++i)
        {
            std::cout << i << ',' << detected.corners[i].x << ',' << detected.corners[i].y << '\n';
        }
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#ifdef _WIN32

int wmain(int argc, wchar_t **argv)
{
    // Wide command-line arguments preserve Unicode paths on Windows.
    if (argc != 2)
    {
        std::cerr << "Usage: calibration_detect_cli <9x6-image>\n";
        return 2;
    }
    return run(std::filesystem::path(argv[1]));
}

#else

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: calibration_detect_cli <9x6-image>\n";
        return 2;
    }
    return run(std::filesystem::u8path(argv[1]));
}

#endif
