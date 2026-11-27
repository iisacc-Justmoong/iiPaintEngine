#include "RasterEditOperations.h"
#include "Render/Compositor.h"
#include "Selection/SelectionOperations.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace {
// Validate scalar policies rather than silently accepting NaN or wrapping inputs.
bool validOpacity(double value) { return std::isfinite(value) && value >= 0 && value <= 1; }
// Coordinate arithmetic is widened before the already-validated conversion.
DevicePixelPoint pointAt(DevicePixelRect bounds, int x, int y)
{
    return {static_cast<Types::Pixel>(std::int64_t(bounds.origin.x) + x),
            static_cast<Types::Pixel>(std::int64_t(bounds.origin.y) + y)};
}
std::uint32_t withScaledAlpha(std::uint32_t color, double amount)
{
    const auto alpha = static_cast<std::uint32_t>(std::lround(((color >> 24U) & 255U) * amount));
    return (color & 0x00ffffffU) | (alpha << 24U);
}
bool sameBounds(DevicePixelRect a, DevicePixelRect b)
{
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.width == b.width && a.height == b.height;
}
// Premultiplied interpolation prevents invisible RGB from coloring a faded edge.
std::uint32_t interpolate(std::uint32_t a, std::uint32_t b, double amount)
{
    const double aa = double((a >> 24) & 255U) / 255, ba = double((b >> 24) & 255U) / 255;
    const double alpha = aa * (1 - amount) + ba * amount;
    std::uint32_t result = std::uint32_t(std::lround(alpha * 255)) << 24U;
    if (alpha == 0) return result;
    for (unsigned shift : {0U,8U,16U}) {
        const double component = (double((a >> shift) & 255U) * aa * (1 - amount)
                                + double((b >> shift) & 255U) * ba * amount) / alpha;
        result |= std::uint32_t(std::clamp<long>(std::lround(component),0,255)) << shift;
    }
    return result;
}
}
RasterResult<SelectionCutResult> SelectionCutPatch::execute(const RasterImageData &image,
                                                            const RasterSelectionData &selection) const
{
    if (!rasterImageValid(image) || !rasterSelectionValid(selection))
        return std::unexpected(RasterOperationError::InvalidArgument);
    SelectionCutResult result{{image, image}, image};
    for (int y = 0; y < image.bounds.height; ++y) for (int x = 0; x < image.bounds.width; ++x) {
        const auto i = std::size_t(y) * image.bounds.width + x;
        const double amount = rasterSelectionAt(selection, pointAt(image.bounds,x,y)) / 255.0;
        result.patch.after.argb[i] = withScaledAlpha(image.argb[i], 1 - amount);
        result.clipboard.argb[i] = withScaledAlpha(image.argb[i], amount);
    }
    return result;
}
RasterResult<RasterEditPatchData> SelectionClearPatch::execute(const RasterImageData &image,
                                                               const RasterSelectionData &selection) const
{
    if (!rasterImageValid(image) || !rasterSelectionValid(selection))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{image,image};
    for (int y = 0; y < image.bounds.height; ++y) for (int x = 0; x < image.bounds.width; ++x) {
        const auto i = std::size_t(y) * image.bounds.width + x;
        result.after.argb[i] = withScaledAlpha(image.argb[i], 1 - rasterSelectionAt(selection,pointAt(image.bounds,x,y)) / 255.0);
    }
    return result;
}
RasterResult<RasterEditPatchData> PastePlacementPlan::execute(const RasterImageData &target,
        const RasterImageData &clipboard, DevicePixelPoint placement, double opacity) const
{
    if (!rasterImageValid(target) || !rasterImageValid(clipboard) || !validOpacity(opacity))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{target,target};
    if (opacity == 0) return result;
    for (int y = 0; y < target.bounds.height; ++y) for (int x = 0; x < target.bounds.width; ++x) {
        const auto p = pointAt(target.bounds,x,y);
        const auto sx = std::int64_t(p.x) - placement.x, sy = std::int64_t(p.y) - placement.y;
        if (sx < 0 || sy < 0 || sx >= clipboard.bounds.width || sy >= clipboard.bounds.height) continue;
        const auto source = clipboard.argb[std::size_t(sy) * clipboard.bounds.width + std::size_t(sx)];
        if ((source >> 24U) == 0) continue;
        const auto i = std::size_t(y) * target.bounds.width + x;
        result.after.argb[i] = compositeRasterPixel(source,target.argb[i],RasterBlendMode::SourceOver,opacity);
    }
    return result;
}
RasterResult<RasterEditPatchData> MaskedFillEvaluator::execute(const RasterImageData &target,
        const RasterSelectionData &selection, std::uint32_t argb, double opacity) const
{
    if (!rasterImageValid(target) || !rasterSelectionValid(selection) || !validOpacity(opacity))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{target,target};
    if (opacity == 0 || (argb >> 24U) == 0) return result;
    for (int y = 0; y < target.bounds.height; ++y) for (int x = 0; x < target.bounds.width; ++x) {
        const auto coverage = rasterSelectionAt(selection,pointAt(target.bounds,x,y));
        if (!coverage) continue;
        const auto i = std::size_t(y) * target.bounds.width + x;
        result.after.argb[i] = compositeRasterPixel(argb,target.argb[i],RasterBlendMode::SourceOver,
                                                    opacity * coverage / 255.0);
    }
    return result;
}
RasterResult<RasterEditPatchData> SelectionBoundaryStroker::execute(const RasterImageData &target,
        const RasterSelectionData &selection, std::uint32_t radius, std::uint32_t argb, double opacity) const
{
    if (!rasterImageValid(target) || !rasterSelectionValid(selection) || !validOpacity(opacity))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{target,target};
    if (opacity == 0 || radius == 0 || (argb >> 24U) == 0) return result;
    auto eroded = iiPaintEngineDetail::selectionExtremum(selection.alpha,selection.bounds.width,
                                                         selection.bounds.height,radius,true);
    RasterSelectionData edge{selection.bounds,std::move(eroded)};
    for (std::size_t i = 0; i < edge.alpha.size(); ++i)
        edge.alpha[i] = static_cast<std::uint8_t>(int(selection.alpha[i]) - int(edge.alpha[i]));
    for (int y = 0; y < target.bounds.height; ++y) for (int x = 0; x < target.bounds.width; ++x) {
        const auto coverage = rasterSelectionAt(edge,pointAt(target.bounds,x,y));
        if (!coverage) continue;
        const auto i = std::size_t(y) * target.bounds.width + x;
        result.after.argb[i] = compositeRasterPixel(argb,target.argb[i],RasterBlendMode::SourceOver,
                                                    opacity * coverage / 255.0);
    }
    return result;
}
RasterResult<RasterEditPatchData> RasterEditFade::execute(const RasterEditPatchData &patch, double amount) const
{
    if (!rasterImageValid(patch.before) || !rasterImageValid(patch.after)
            || !sameBounds(patch.before.bounds,patch.after.bounds) || !validOpacity(amount))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{patch.before, amount == 1 ? patch.after : patch.before};
    if (amount == 0 || amount == 1) return result;
    for (std::size_t i = 0; i < result.after.argb.size(); ++i)
        result.after.argb[i] = interpolate(patch.before.argb[i],patch.after.argb[i],amount);
    return result;
}

RasterResult<RasterEditPatchData> RasterTransformCommit::execute(const RasterImageData &target,
        const RasterImageData &preview, const RasterSelectionData *eraseSelection, double opacity) const
{
    if (!rasterImageValid(target) || !rasterImageValid(preview)
            || (eraseSelection && !rasterSelectionValid(*eraseSelection)) || !validOpacity(opacity))
        return std::unexpected(RasterOperationError::InvalidArgument);
    RasterEditPatchData result{target,target};
    for (int y=0;y<target.bounds.height;++y) for(int x=0;x<target.bounds.width;++x) {
        const auto point = pointAt(target.bounds, x, y);
        const auto index=std::size_t(y)*target.bounds.width+x;
        auto pixel=target.argb[index];
        if (eraseSelection)
            pixel = withScaledAlpha(pixel, 1-rasterSelectionAt(*eraseSelection,point)/255.0);
        const auto source=rasterImageAt(preview,point);
        if ((source>>24U) && opacity) pixel=compositeRasterPixel(source,pixel,RasterBlendMode::SourceOver,opacity);
        result.after.argb[index]=pixel;
    }
    return result;
}
