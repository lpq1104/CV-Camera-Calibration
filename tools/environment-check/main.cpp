// Check the C++ and OpenCV environment with image decoding, corner detection and projection.

#include "CalibrationContracts.hpp"
#include <opencv2/calib3d.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

// Smoke-test compilation, image loading and OpenCV calls; engine algorithms have separate tests.
int check(const std::filesystem::path& path) {
    try {
        // Decode file bytes to support Chinese characters in the project path.
        std::ifstream stream(path, std::ios::binary);
        if (!stream) throw std::runtime_error("Cannot open image file");
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(stream)), {});
        auto image = cv::imdecode(bytes, cv::IMREAD_COLOR);
        if (image.empty()) throw std::runtime_error("Cannot decode image");
        cv::Mat gray;
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
        std::vector<cv::Point2f> corners;
        if (!cv::findChessboardCorners(gray, {9, 6}, corners,
                cv::CALIB_CB_ADAPTIVE_THRESH | cv::CALIB_CB_NORMALIZE_IMAGE))
            throw std::runtime_error("9x6 board was not detected");
        cv::cornerSubPix(gray, corners, {11, 11}, {-1, -1},
            {cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 30, 0.01});
        camcalib::Outcome<camcalib::DetectionResult> outcome =
            camcalib::DetectionResult{"environment-fixture", image.size(), corners};
        const auto& detected = std::get<camcalib::DetectionResult>(outcome);
        if (detected.corners.size() != 54) throw std::runtime_error("Incorrect point count");
        // Verify pinhole/fisheye APIs with double-precision matrices without fitting real intrinsics here.
        const cv::Matx33d K(500, 0, 320, 0, 500, 240, 0, 0, 1);
        const std::vector<cv::Point3d> object{{0,0,0}, {20,0,0}, {0,20,0}};
        std::vector<cv::Point2d> pinhole, fisheye;
        cv::projectPoints(object, cv::Vec3d(0,0,0), cv::Vec3d(0,0,500),
            K, cv::Mat::zeros(5,1,CV_64F), pinhole);
        cv::fisheye::projectPoints(object, fisheye, cv::Vec3d(0,0,0),
            cv::Vec3d(0,0,500), K, cv::Vec4d(0,0,0,0));
        for (const auto& points : {pinhole, fisheye}) {
            if (points.size() != 3) throw std::runtime_error("Projection count mismatch");
            for (const auto& p : points)
                if (!std::isfinite(p.x) || !std::isfinite(p.y))
                    throw std::runtime_error("Non-finite projection");
        }
        cv::drawChessboardCorners(image, {9,6}, corners, true);
        if (!cv::imencode(".png", image, bytes)) throw std::runtime_error("PNG encoding failed");
        std::ofstream output("environment-corners.png", std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) throw std::runtime_error("PNG write failed");
        std::cout << "OpenCV=" << CV_VERSION << "\nContract=" << camcalib::kContractVersion
                  << "\nImage=" << image.cols << 'x' << image.rows
                  << "\nCorners=" << corners.size()
                  << "\nC++17/filesystem/variant: PASS\nPinhole/fisheye projection: PASS"
                  << "\nImage decode/encode and corner refinement: PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) { std::cerr << "Expected one image path\n"; return 2; }
    return check(std::filesystem::path(argv[1]));
}
#else
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "Expected one image path\n"; return 2; }
    return check(std::filesystem::u8path(argv[1]));
}
#endif
