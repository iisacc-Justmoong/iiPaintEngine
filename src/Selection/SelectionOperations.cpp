#include "SelectionOperations.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace {
// The selection output owns its buffer; allocation is limited by valid bounds.
RasterSelectionData blank(DevicePixelRect bounds)
{
    return {bounds, std::vector<std::uint8_t>(std::size_t(bounds.width) * std::size_t(bounds.height), 0)};
}
// The same maximum-channel metric is shared by global and connected selection.
bool similar(std::uint32_t a, std::uint32_t b, unsigned tolerance)
{
    for (unsigned shift : {0U, 8U, 16U, 24U}) {
        const int lhs = int((a >> shift) & 255U), rhs = int((b >> shift) & 255U);
        if (std::abs(lhs - rhs) > int(tolerance)) return false;
    }
    return true;
}
}
// Sliding extrema avoid work proportional to radius, even for large radii.
std::vector<std::uint8_t> iiPaintEngineDetail::selectionExtremum(const std::vector<std::uint8_t> &input, int width, int height,
                                   std::uint32_t radius, bool minimum)
{
    std::vector<std::uint8_t> temporary(input.size()), output(input.size());
    auto pass = [&](const auto &source, auto &destination, int lines, int length, bool horizontal) {
        for (int line = 0; line < lines; ++line) {
            std::deque<int> candidates;
            std::int64_t next = 0;
            auto index = [&](int position) -> std::size_t {
                return horizontal ? std::size_t(line) * width + position : std::size_t(position) * width + line;
            };
            for (int position = 0; position < length; ++position) {
                const auto right = std::min<std::int64_t>(length - 1, std::int64_t(position) + radius);
                while (next <= right) {
                    const auto value = source[index(static_cast<int>(next))];
                    while (!candidates.empty() && (minimum ? source[index(candidates.back())] >= value
                                                            : source[index(candidates.back())] <= value))
                        candidates.pop_back();
                    candidates.push_back(static_cast<int>(next++));
                }
                const auto left = std::int64_t(position) - radius;
                while (!candidates.empty() && candidates.front() < left) candidates.pop_front();
                const bool outside = left < 0 || std::int64_t(position) + radius >= length;
                destination[index(position)] = minimum && outside ? 0 : source[index(candidates.front())];
            }
        }
    };
    pass(input, temporary, height, width, true);
    pass(temporary, output, width, height, false);
    return output;
}
RasterResult<RasterSelectionData> RasterSelectionSnapshot::execute(const SelectionState &selection,
                                                                    DevicePixelRect bounds) const
{
    // The existing selection evaluator owns feather and inversion semantics;
    // this operation only freezes those semantics over a caller-chosen extent.
    if (!rasterBoundsValid(bounds)) return std::unexpected(RasterOperationError::InvalidArgument);
    auto output = blank(bounds);
    for (int y = 0; y < bounds.height; ++y) for (int x = 0; x < bounds.width; ++x) {
        const DevicePixelPoint point{static_cast<Types::Pixel>(std::int64_t(bounds.origin.x) + x),
                                     static_cast<Types::Pixel>(std::int64_t(bounds.origin.y) + y)};
        output.alpha[std::size_t(y) * bounds.width + x] =
                static_cast<std::uint8_t>(std::lround(std::clamp(selectionAlphaAt(selection, point), 0.0, 1.0) * 255));
    }
    return output;
}
RasterResult<SelectionRefinementState> SelectionRefinementSession::execute(const SelectionRefinementState &state,
        RasterSessionAction action, const RasterSelectionData *candidate) const
{
    // Copying the value before a transition keeps earlier states available to the caller.
    if (action == RasterSessionAction::Begin) {
        if (state.active) return std::unexpected(RasterOperationError::InvalidState);
        if (!candidate || !rasterSelectionValid(*candidate)) return std::unexpected(RasterOperationError::InvalidArgument);
        return SelectionRefinementState{true, *candidate, *candidate};
    }
    if (!state.active || !rasterSelectionValid(state.original) || !rasterSelectionValid(state.current))
        return std::unexpected(RasterOperationError::InvalidState);
    auto next = state;
    switch (action) {
    case RasterSessionAction::Update:
        if (!candidate || !rasterSelectionValid(*candidate)) return std::unexpected(RasterOperationError::InvalidArgument);
        next.current = *candidate;
        break;
    case RasterSessionAction::Commit: next.active = false; break;
    case RasterSessionAction::Cancel: next.current = next.original; next.active = false; break;
    default: return std::unexpected(RasterOperationError::InvalidArgument);
    }
    return next;
}
RasterResult<RasterSelectionData> SelectionMorphology::execute(const RasterSelectionData &selection,
        SelectionMorphologyKind kind, std::uint32_t radius) const
{
    // Two one-dimensional extrema passes implement the square kernel without radius-dependent work.
    if (!rasterSelectionValid(selection) || (kind != SelectionMorphologyKind::Grow
            && kind != SelectionMorphologyKind::Shrink && kind != SelectionMorphologyKind::Border))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterSelectionData output{selection.bounds, iiPaintEngineDetail::selectionExtremum(selection.alpha, selection.bounds.width,
                                    selection.bounds.height, radius, kind != SelectionMorphologyKind::Grow)};
    if (kind == SelectionMorphologyKind::Border)
        for (std::size_t i = 0; i < output.alpha.size(); ++i)
            output.alpha[i] = static_cast<std::uint8_t>(int(selection.alpha[i]) - int(output.alpha[i]));
    return output;
}
RasterResult<RasterSelectionData> SimilarColorSelector::execute(const RasterImageData &image,
        std::uint32_t argb, std::uint8_t tolerance) const
{
    // Independent pixels deliberately do not constrain this selection by connectivity.
    if (!rasterImageValid(image)) return std::unexpected(RasterOperationError::InvalidArgument);
    auto output = blank(image.bounds);
    for (std::size_t i = 0; i < image.argb.size(); ++i)
        output.alpha[i] = similar(image.argb[i], argb, tolerance) ? 255 : 0;
    return output;
}
RasterResult<RasterSelectionData> ContiguousSelectionGrower::execute(const RasterImageData &image,
        DevicePixelPoint seed, std::uint8_t tolerance, PixelConnectivity connectivity) const
{
    // Accepted pixels form the work queue; all candidates compare with the immutable seed color.
    if (!rasterImageValid(image) || (connectivity != PixelConnectivity::Four && connectivity != PixelConnectivity::Eight))
        return std::unexpected(RasterOperationError::InvalidArgument);
    const auto sx = std::int64_t(seed.x) - image.bounds.origin.x, sy = std::int64_t(seed.y) - image.bounds.origin.y;
    if (sx < 0 || sy < 0 || sx >= image.bounds.width || sy >= image.bounds.height)
        return std::unexpected(RasterOperationError::InvalidArgument);
    const auto width = std::size_t(image.bounds.width), height = std::size_t(image.bounds.height);
    const auto first = std::size_t(sy) * width + std::size_t(sx);
    auto output = blank(image.bounds);
    std::vector<std::size_t> queue{first};
    output.alpha[first] = 255;
    for (std::size_t current = 0; current < queue.size(); ++current) {
        const auto x = static_cast<int>(queue[current] % width), y = static_cast<int>(queue[current] / width);
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            if ((!dx && !dy) || (connectivity == PixelConnectivity::Four && dx && dy)) continue;
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || std::size_t(nx) >= width || std::size_t(ny) >= height) continue;
            const auto index = std::size_t(ny) * width + std::size_t(nx);
            if (!output.alpha[index] && similar(image.argb[index], image.argb[first], tolerance)) {
                output.alpha[index] = 255;
                queue.push_back(index);
            }
        }
    }
    return output;
}
