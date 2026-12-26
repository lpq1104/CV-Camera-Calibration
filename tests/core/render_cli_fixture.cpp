#include <opencv2/calib3d.hpp>
#include <opencv2/imgcodecs.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

int generate(const fs::path& root)
{
    try
    {
        const cv::Matx33d camera(400, 0, 320, 0, 410, 240, 0, 0, 1);
        std::vector<cv::Point2f> pixels;
        for (int y = 0; y < 480; ++y)
        {
            for (int x = 0; x < 640; ++x)
            {
                pixels.emplace_back(static_cast<float>(x), static_cast<float>(y));
            }
        }
        for (bool fish : {false, true})
        {
            const auto folder = root / (fish ? "fisheye" : "pinhole");
            fs::create_directories(folder);
            std::vector<cv::Point2f> rays;
            if (fish)
            {
                cv::fisheye::undistortPoints(pixels, rays, camera, cv::Vec4d(0, 0, 0, 0));
            }
            else
            {
                cv::undistortPoints(pixels, rays, camera, cv::Mat::zeros(5, 1, CV_64F));
            }

            // Render images directly from camera-ray intersections with the board plane, without detector-generated corner inputs.
            for (int i = 0; i < 10; ++i)
            {
                cv::Matx33d rotation;
                cv::Rodrigues(cv::Vec3d(-0.28 + 0.13 * (i % 5), -0.3 + 0.16 * (i % 4), 0.02 * i), rotation);
                const cv::Vec3d translation(-140.0 + 20 * (i % 4), -100.0 + 25 * (i % 3), 440.0 + 20 * (i % 5));
                const auto inverse = rotation.t();
                const auto offset = inverse * translation;
                cv::Mat image(480, 640, CV_8UC1, cv::Scalar(220));
                for (int y = 0; y < 480; ++y)
                {
                    for (int x = 0; x < 640; ++x)
                    {
                        const auto ray = inverse * cv::Vec3d(rays[y * 640 + x].x, rays[y * 640 + x].y, 1);
                        if (std::abs(ray[2]) < 1e-9)
                        {
                            continue;
                        }
                        const double distance = offset[2] / ray[2];
                        const auto point = distance * ray - offset;
                        const double col = (point[0] + 30.0) / 30.0;
                        const double row = (point[1] + 30.0) / 30.0;
                        if (distance > 0 && col >= 0 && col < 10 && row >= 0 && row < 7)
                        {
                            image.at<unsigned char>(y, x) = (static_cast<int>(col) + static_cast<int>(row)) % 2 ? 255 : 0;
                        }
                    }
                }
                std::vector<unsigned char> bytes;
                cv::imencode(".png", image, bytes);
                std::ofstream output(folder / ("board-" + std::to_string(i) + ".png"), std::ios::binary);
                output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                output.close();
                if (!output)
                {
                    throw std::runtime_error("Cannot write fixture image");
                }
            }
            // Use an invalid image to verify per-file failure reporting while valid images continue through the pipeline.
            std::ofstream(folder / "broken.png") << "not an image";
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
{
    return argc == 2 ? generate(fs::path(argv[1])) : 2;
}
#else
int main(int argc, char** argv)
{
    return argc == 2 ? generate(fs::u8path(argv[1])) : 2;
}
#endif
