#include "RasterData.h"
#include <cstddef>
#include <cstdint>
#include <limits>

bool rasterBoundsValid(DevicePixelRect bounds) noexcept
{
    constexpr std::int64_t maxDimension = 16384;
    constexpr std::uint64_t maxCount = 64ULL * 1024 * 1024;
    if (bounds.width <= 0 || bounds.height <= 0 || bounds.width > maxDimension || bounds.height > maxDimension)
        return false;
    const auto xLast = std::int64_t(bounds.origin.x) + bounds.width - 1;
    const auto yLast = std::int64_t(bounds.origin.y) + bounds.height - 1;
    return xLast <= std::numeric_limits<Types::Pixel>::max()
            && yLast <= std::numeric_limits<Types::Pixel>::max()
            && std::uint64_t(bounds.width) * std::uint64_t(bounds.height) <= maxCount;
}
bool rasterImageValid(const RasterImageData &image) noexcept
{
    return rasterBoundsValid(image.bounds)
            && image.argb.size() == std::size_t(image.bounds.width) * std::size_t(image.bounds.height);
}
bool rasterSelectionValid(const RasterSelectionData &selection) noexcept
{
    return rasterBoundsValid(selection.bounds)
            && selection.alpha.size() == std::size_t(selection.bounds.width) * std::size_t(selection.bounds.height);
}
std::uint8_t rasterSelectionAt(const RasterSelectionData &selection, DevicePixelPoint point) noexcept
{
    const auto x = std::int64_t(point.x) - selection.bounds.origin.x;
    const auto y = std::int64_t(point.y) - selection.bounds.origin.y;
    if (x < 0 || y < 0 || x >= selection.bounds.width || y >= selection.bounds.height) return 0;
    const auto index = std::size_t(y) * std::size_t(selection.bounds.width) + std::size_t(x);
    return index < selection.alpha.size() ? selection.alpha[index] : 0;
}
std::uint32_t rasterImageAt(const RasterImageData &image, DevicePixelPoint point) noexcept
{
    const auto x = std::int64_t(point.x) - image.bounds.origin.x;
    const auto y = std::int64_t(point.y) - image.bounds.origin.y;
    if (x < 0 || y < 0 || x >= image.bounds.width || y >= image.bounds.height) return 0;
    const auto index = std::size_t(y) * std::size_t(image.bounds.width) + std::size_t(x);
    return index < image.argb.size() ? image.argb[index] : 0;
}
