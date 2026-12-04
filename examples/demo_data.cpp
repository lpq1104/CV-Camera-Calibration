#include "DemoData.hpp"

#include <iostream>

int main()
{
    // 无需相机或图片，B/C 可照此代码直接取得结构化的双模型模拟结果。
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
