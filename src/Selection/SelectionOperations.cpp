#include "SelectionOperations.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <unordered_set>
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

RasterResult<RasterSelectionData> SelectionColorExpansion::execute(const RasterImageData& image,
        const RasterSelectionData& selection, const SelectionColorExpansionOptions& options) const
{
    const auto& a = image.bounds;
    const auto& b = selection.bounds;
    if (!rasterImageValid(image) || !rasterSelectionValid(selection) || a.origin.x != b.origin.x ||
        a.origin.y != b.origin.y || a.width != b.width || a.height != b.height ||
        (options.mode != SelectionColorExpansionMode::Contiguous && options.mode != SelectionColorExpansionMode::Similar) ||
        (options.metric != SelectionColorMetric::StraightRGBA && options.metric != SelectionColorMetric::PremultipliedRGBA) ||
        (options.connectivity != PixelConnectivity::Four && options.connectivity != PixelConnectivity::Eight) ||
        !std::isfinite(options.tolerance) || options.tolerance < 0 || options.tolerance > 1 ||
        !options.maximumUniqueColors || !options.maximumColorComparisons)
        return std::unexpected(RasterOperationError::InvalidArgument);

    // A full selection cannot gain pixels, even when it contains more unique
    // colors than the budget needed for an actual expansion.
    if (std::ranges::all_of(selection.alpha, [](auto coverage) { return coverage != 0; }))
        return selection;

    // Each component occupies 16 bits at a common 65025 scale. Premultiplied
    // channels use RGB * alpha exactly, rather than losing precision through
    // an intermediate 8-bit conversion. Alpha itself remains an independent
    // component, and hidden RGB under zero alpha cannot affect the result.
    const auto sample = [&](std::uint32_t pixel) {
        const std::uint64_t alpha = pixel >> 24;
        const std::uint64_t multiplier = options.metric == SelectionColorMetric::PremultipliedRGBA ? alpha : 255;
        std::uint64_t key = 0;
        for (unsigned channel = 0; channel < 3; ++channel)
            key |= (((pixel >> (8 * channel)) & 255U) * multiplier) << (16 * channel);
        return key | ((alpha * 255) << 48);
    };
    std::unordered_set<std::uint64_t> colors;
    colors.reserve(std::min<std::size_t>(image.argb.size(), 4096));
    std::size_t selected = 0;
    for (std::size_t i = 0; i < selection.alpha.size(); ++i) if (selection.alpha[i]) {
        ++selected;
        colors.insert(sample(image.argb[i]));
        if (colors.size() > options.maximumUniqueColors)
            return std::unexpected(RasterOperationError::BudgetExceeded);
    }
    if (!selected) return std::unexpected(RasterOperationError::InvalidState);
    auto result = selection;
    if (options.tolerance == 1) {
        std::fill(result.alpha.begin(), result.alpha.end(), 255);
        for (std::size_t i = 0; i < selection.alpha.size(); ++i)
            if (selection.alpha[i]) result.alpha[i] = selection.alpha[i];
        return result;
    }

    // Every eligible reference lies in the candidate bucket or an adjacent
    // bucket in each dimension. Both bucket probes and actual comparisons use
    // the caller's budget, including the case of many empty buckets.
    const double threshold = options.tolerance * 65025;
    const auto width = std::uint32_t(std::floor(threshold)) + 1;
    const auto bucket = [width](std::uint64_t value) {
        std::uint64_t key = 0;
        for (unsigned shift : {0U, 16U, 32U, 48U})
            key |= (((value >> shift) & 65535U) / width) << shift;
        return key;
    };
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> buckets;
    if (options.tolerance) {
        buckets.reserve(colors.size());
        // Stable order makes budget failures independent of host hash ordering.
        std::vector<std::uint64_t> ordered(colors.begin(), colors.end());
        std::sort(ordered.begin(), ordered.end());
        for (const auto color : ordered) buckets[bucket(color)].push_back(color);
    }
    std::uint64_t comparisons = 0;
    const auto matches = [&](std::uint32_t pixel) -> RasterResult<bool> {
        const auto color = sample(pixel);
        if (!options.tolerance) {
            if (++comparisons > options.maximumColorComparisons)
                return std::unexpected(RasterOperationError::BudgetExceeded);
            return colors.contains(color);
        }
        const auto key = bucket(color);
        const int maximum = int(65025 / width);
        const int v0 = int(key & 65535U), v1 = int((key >> 16) & 65535U);
        const int v2 = int((key >> 32) & 65535U), v3 = int((key >> 48) & 65535U);
        for (int d0 = -1; d0 <= 1; ++d0) for (int d1 = -1; d1 <= 1; ++d1)
            for (int d2 = -1; d2 <= 1; ++d2) for (int d3 = -1; d3 <= 1; ++d3) {
                const int c0 = v0 + d0, c1 = v1 + d1, c2 = v2 + d2, c3 = v3 + d3;
                if (c0 < 0 || c1 < 0 || c2 < 0 || c3 < 0 ||
                    c0 > maximum || c1 > maximum || c2 > maximum || c3 > maximum) continue;
                const auto k = std::uint64_t(c0) | (std::uint64_t(c1) << 16) |
                               (std::uint64_t(c2) << 32) | (std::uint64_t(c3) << 48);
                if (++comparisons > options.maximumColorComparisons)
                    return std::unexpected(RasterOperationError::BudgetExceeded);
                const auto found = buckets.find(k);
                if (found == buckets.end()) continue;
                for (const auto seed : found->second) {
                    if (++comparisons > options.maximumColorComparisons)
                        return std::unexpected(RasterOperationError::BudgetExceeded);
                    bool close = true;
                    for (unsigned shift : {0U, 16U, 32U, 48U}) {
                        const int lhs = int((color >> shift) & 65535U), rhs = int((seed >> shift) & 65535U);
                        if (std::abs(lhs - rhs) > threshold) { close = false; break; }
                    }
                    if (close) return true;
                }
            }
        return false;
    };

    if (options.mode == SelectionColorExpansionMode::Similar) {
        for (std::size_t i = 0; i < result.alpha.size(); ++i) if (!selection.alpha[i]) {
            const auto match = matches(image.argb[i]);
            if (!match) return std::unexpected(match.error());
            if (*match) result.alpha[i] = 255;
        }
        return result;
    }

    // Eligibility depends only on the original seed colors, so rejected
    // candidates never need to be revisited from another neighbor.
    std::vector<std::uint8_t> visited(result.alpha.size(), 0);
    std::vector<std::uint32_t> queue;
    const int stride = a.width, height = a.height;
    const auto neighbors = [&](std::uint32_t index, const auto& visit) {
        const int x = int(index % std::uint32_t(stride)), y = int(index / std::uint32_t(stride));
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            if ((!dx && !dy) || (options.connectivity == PixelConnectivity::Four && dx && dy)) continue;
            const int nx = x + dx, ny = y + dy;
            if (nx >= 0 && ny >= 0 && nx < stride && ny < height)
                visit(std::uint32_t(ny) * std::uint32_t(stride) + std::uint32_t(nx));
        }
    };
    for (std::size_t i = 0; i < result.alpha.size(); ++i) if (selection.alpha[i]) visited[i] = 1;
    for (std::size_t i = 0; i < result.alpha.size(); ++i) if (selection.alpha[i]) {
        bool boundary = false;
        neighbors(std::uint32_t(i), [&](std::uint32_t next) { boundary |= visited[next] == 0; });
        if (boundary) queue.push_back(std::uint32_t(i));
    }
    for (std::size_t current = 0; current < queue.size(); ++current) {
        bool budgetExceeded = false;
        neighbors(queue[current], [&](std::uint32_t next) {
            if (visited[next] || budgetExceeded) return;
            visited[next] = 2;
            const auto match = matches(image.argb[next]);
            if (!match) { budgetExceeded = true; return; }
            if (*match) { visited[next] = 1; result.alpha[next] = 255; queue.push_back(next); }
        });
        if (budgetExceeded) return std::unexpected(RasterOperationError::BudgetExceeded);
    }
    return result;
}
