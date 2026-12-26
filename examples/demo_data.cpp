// Print deterministic synthetic calibration summaries for both supported lens models.

#include "DemoData.hpp"

#include <iostream>

int main()
{
    // Obtain deterministic results for both lens models without a camera or input images.
    for (auto model : {camcalib::LensModel::Pinhole, camcalib::LensModel::Fisheye})
    {
        const auto data = camcalib::demo::makeDemoData(model);
        std::cout << data.banner << '\n' << data.result.solution.resultId
                  << " images=" << data.images.size()
                  << " overall_rms=" << data.result.errors.overallRmsPx << '\n';
        for (const auto& view : data.result.errors.perView)
        {
            std::cout << view.imageId << " rms=" << view.rmsPx << '\n';
        }
    }
}
