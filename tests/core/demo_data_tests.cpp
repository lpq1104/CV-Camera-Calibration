#include "DemoData.hpp"

#include <opencv2/calib3d.hpp>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <unordered_set>

void require(bool condition)
{
    if (!condition)
    {
        throw std::runtime_error("Demo data consistency check failed");
    }
}

int main()
{
    try
    {
        for (auto model : {camcalib::LensModel::Pinhole, camcalib::LensModel::Fisheye})
        {
            const auto data = camcalib::demo::makeDemoData(model);
            auto second = camcalib::demo::makeDemoData(model);
            require(data.simulated && !data.openCvRmsMeasured && !data.banner.empty());
            require(data.images.size() == 4 && data.canvases.size() == 4 && data.detections.size() == 3);
            require(data.result.solution.D.size() == (model == camcalib::LensModel::Pinhole ? 5u : 4u));
            std::unordered_set<std::string> ids;
            for (const auto& image : data.images)
            {
                require(ids.insert(image.imageId).second && image.pathUtf8.empty());
            }
            double squared = 0.0;
            std::size_t count = 0;
            for (std::size_t i = 0; i < 3; ++i)
            {
                const auto& view = data.result.solution.views[i];
                const auto& again = second.result.solution.views[i];
                require(view.imageId == data.images[i].imageId && view.imageId == data.detections[i].imageId);
                require(view.projected == again.projected && view.observed == again.observed);
                require(view.observed.size() == 54 && view.projected.size() == 54);
                double perImage = 0.0;
                // Compute statistics independently in the test without calling the demo factory statistics logic.
                for (std::size_t j = 0; j < 54; ++j)
                {
                    const double dx = view.observed[j].x - view.projected[j].x;
                    const double dy = view.observed[j].y - view.projected[j].y;
                    perImage += dx * dx + dy * dy;
                    require(view.observed[j].x >= 0 && view.observed[j].x < 640 &&
                            view.observed[j].y >= 0 && view.observed[j].y < 480);
                }
                require(std::abs(std::sqrt(perImage / 54) - data.result.errors.perView[i].rmsPx) < 1e-9);
                require(std::abs(data.result.errors.perView[i].rmsPx - 0.625 * (i + 1)) < 1e-5);
                require(data.result.errors.perView[i].imageId == view.imageId);
                squared += perImage;
                count += 54;
                require(cv::norm(data.canvases[i], second.canvases[i], cv::NORM_INF) == 0.0);
                require(data.canvases[i].data != second.canvases[i].data);
            }
            require(std::abs(std::sqrt(squared / count) - data.result.errors.overallRmsPx) < 1e-9);
            require(!data.images.back().selected && data.images.back().detectionState == camcalib::DetectionState::Failed);
            require(data.detectionFailure.imageId == data.images.back().imageId);
            second.canvases[0].setTo(0);
            require(cv::norm(data.canvases[0], second.canvases[0], cv::NORM_INF) > 0.0);
        }
        std::cout << "PASS: dual-model deterministic demo, IDs, RMS, failure row, independent buffers\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
