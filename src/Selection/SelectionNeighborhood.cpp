#include "SelectionNeighborhood.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

// A bounded monotone queue implements each extrema pass in linear time. Its
// single caller-owned scratch vector is reused for rows and columns; zero
// padding participates in minima but cannot increase a maximum.
std::vector<std::uint8_t> extrema(const std::vector<std::uint8_t>& input,
                                  int width, int height, int radius, bool minimum)
{
    std::vector<std::uint8_t> temporary(input.size()), output(input.size());
    std::vector<int> queue(std::size_t(std::max(width, height)));
    const auto pass = [&](const auto& source, auto& destination, int lines, int length, bool horizontal) {
        for (int line = 0; line < lines; ++line) {
            int head = 0, tail = 0, next = 0;
            const auto index = [&](int position) -> std::size_t {
                return horizontal ? std::size_t(line) * width + position : std::size_t(position) * width + line;
            };
            for (int position = 0; position < length; ++position) {
                const int right = std::min(length - 1, position + radius);
                while (next <= right) {
                    const auto value = source[index(next)];
                    while (tail > head && (minimum ? source[index(queue[std::size_t(tail - 1)])] >= value
                                                   : source[index(queue[std::size_t(tail - 1)])] <= value)) --tail;
                    queue[std::size_t(tail++)] = next++;
                }
                const int left = position - radius;
                while (head < tail && queue[std::size_t(head)] < left) ++head;
                const bool outside = left < 0 || position + radius >= length;
                destination[index(position)] = minimum && outside ? 0 : source[index(queue[std::size_t(head)])];
            }
        }
    };
    pass(input, temporary, height, width, true);
    pass(temporary, output, width, height, false);
    return output;
}

// Both estimates are conservative and fit uint64 because validated dimensions
// are at most 16384 and the public radius is at most 100.
bool permitted(const SelectionNeighborhoodBudget& budget, std::uint64_t pixels,
               std::uint64_t operations, std::uint64_t scratch) noexcept
{
    return pixels <= budget.maximumPixels && operations <= budget.maximumOperations &&
           scratch <= budget.maximumScratchBytes;
}

bool validBudget(const SelectionNeighborhoodBudget& budget) noexcept
{
    return budget.maximumPixels && budget.maximumOperations && budget.maximumScratchBytes;
}

} // namespace

RasterResult<RasterSelectionData> SelectionCenteredBorder::execute(
    const RasterSelectionData& selection, std::uint32_t width,
    const SelectionNeighborhoodBudget& budget) const
{
    if (!rasterSelectionValid(selection) || width < 1 || width > 200 || !validBudget(budget))
        return std::unexpected(RasterOperationError::InvalidArgument);
    const auto pixels = std::uint64_t(selection.bounds.width) * std::uint64_t(selection.bounds.height);
    const auto maximumDimension = std::uint64_t(std::max(selection.bounds.width, selection.bounds.height));
    const auto scratch = 3 * pixels + sizeof(int) * maximumDimension;
    const auto operations = 16 * pixels + 4 * maximumDimension;
    if (!permitted(budget, pixels, operations, scratch)) return std::unexpected(RasterOperationError::BudgetExceeded);
    try {
        auto outer = extrema(selection.alpha, selection.bounds.width, selection.bounds.height,
                             int((width + 1) / 2), false);
        const auto inner = extrema(selection.alpha, selection.bounds.width, selection.bounds.height,
                                   int(width / 2), true);
        for (std::size_t i = 0; i < outer.size(); ++i)
            outer[i] = static_cast<std::uint8_t>(int(outer[i]) - int(inner[i]));
        return RasterSelectionData{selection.bounds, std::move(outer)};
    } catch (const std::bad_alloc&) {
        return std::unexpected(RasterOperationError::AllocationFailure);
    } catch (const std::length_error&) {
        return std::unexpected(RasterOperationError::AllocationFailure);
    }
}

RasterResult<RasterSelectionData> SelectionMedianSmoother::execute(
    const RasterSelectionData& selection, std::uint32_t radius,
    const SelectionNeighborhoodBudget& budget) const
{
    if (!rasterSelectionValid(selection) || radius < 1 || radius > 100 || !validBudget(budget))
        return std::unexpected(RasterOperationError::InvalidArgument);
    const int width = selection.bounds.width, height = selection.bounds.height, r = int(radius);
    const auto pixels = std::uint64_t(width) * std::uint64_t(height);
    const auto side = std::uint64_t(2 * r + 1);
    const auto operations = std::uint64_t(height) * side * side +
        std::uint64_t(width - 1) * std::uint64_t(height) * 2 * side + 32 * pixels;
    const auto scratch = pixels + (256 + 16) * sizeof(std::uint32_t);
    if (!permitted(budget, pixels, operations, scratch)) return std::unexpected(RasterOperationError::BudgetExceeded);
    try {
        std::vector<std::uint8_t> output(static_cast<std::size_t>(pixels), std::uint8_t{});
        for (int y = 0; y < height; ++y) {
            std::array<std::uint32_t, 256> histogram{};
            std::array<std::uint32_t, 16> coarse{};
            const auto coverage = [&](int x, int row) -> std::uint8_t {
                return x < 0 || row < 0 || x >= width || row >= height ? 0 :
                    selection.alpha[std::size_t(row) * width + x];
            };
            const auto add = [&](std::uint8_t value) { ++histogram[value]; ++coarse[value >> 4]; };
            const auto remove = [&](std::uint8_t value) { --histogram[value]; --coarse[value >> 4]; };
            for (int dy = -r; dy <= r; ++dy) for (int dx = -r; dx <= r; ++dx) add(coverage(dx, y + dy));
            for (int x = 0; x < width; ++x) {
                auto rank = static_cast<std::uint32_t>(side * side / 2 + 1);
                std::size_t group = 0;
                while (rank > coarse[group]) rank -= coarse[group++];
                std::size_t value = group * 16;
                while (rank > histogram[value]) rank -= histogram[value++];
                output[std::size_t(y) * width + x] = static_cast<std::uint8_t>(value);
                if (x + 1 < width) for (int dy = -r; dy <= r; ++dy) {
                    remove(coverage(x - r, y + dy));
                    add(coverage(x + r + 1, y + dy));
                }
            }
        }
        return RasterSelectionData{selection.bounds, std::move(output)};
    } catch (const std::bad_alloc&) {
        return std::unexpected(RasterOperationError::AllocationFailure);
    } catch (const std::length_error&) {
        return std::unexpected(RasterOperationError::AllocationFailure);
    }
}
