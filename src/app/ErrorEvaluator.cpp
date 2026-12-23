#include "ErrorEvaluator.hpp"
#include <cmath>
#include <unordered_set>
namespace camcalib {
Outcome<ErrorSummary> evaluateErrors(const std::vector<ViewProjection>& views) {
    ErrorSummary summary;
    long double total = 0;
    std::uint64_t count = 0;
    std::unordered_set<ImageId> ids;
    for (const auto& view : views) {
        if (view.imageId.empty() || !ids.insert(view.imageId).second || view.observed.empty() || view.observed.size() != view.projected.size())
            return OperationError{ErrorCode::InvalidPoints, "误差点集为空、重复或未对齐", view.imageId, {}};
        long double squared = 0;
        for (std::size_t i = 0; i < view.observed.size(); ++i) {
            const auto p = view.observed[i], q = view.projected[i];
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(q.x) || !std::isfinite(q.y))
                return OperationError{ErrorCode::InvalidPoints, "误差点集包含非有限数值", view.imageId, {}};
            const long double dx = static_cast<long double>(p.x) - q.x, dy = static_cast<long double>(p.y) - q.y;
            squared += dx*dx + dy*dy;
        }
        const auto n = view.observed.size();
        summary.perView.push_back({view.imageId, n, static_cast<double>(std::sqrt(squared/n))});
        total += squared; count += n;
    }
    if (!count) return OperationError{ErrorCode::InvalidPoints, "没有可计算误差的点", {}, {}};
    summary.overallRmsPx = static_cast<double>(std::sqrt(total/count));
    return summary;
}
}
