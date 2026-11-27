#include "BrushPresetCapture.h"
#include "Brush/BrushResolve.h"
#include <cmath>
#include <cstddef>

RasterResult<BrushPreset> BrushPresetCapture::execute(const BrushPreset &preset,
        const RasterImageData *image, BrushTipCaptureMode mode) const
{
    if (mode != BrushTipCaptureMode::Alpha && mode != BrushTipCaptureMode::InvertedLuminance)
        return std::unexpected(RasterOperationError::InvalidArgument);
    if (image && !rasterImageValid(*image)) return std::unexpected(RasterOperationError::InvalidArgument);
    BrushPreset result = preset;
    if (!image) return result;
    result.tip.width = image->bounds.width;
    result.tip.height = image->bounds.height;
    result.tip.mask.resize(image->argb.size());
    result.tipSequence.tips.clear();
    // A captured tip must be accepted by the same validator as the painting
    // runtime, including its dimensions and the shared mask-byte budget.
    if (!validateBrushPreset(result).empty()) return std::unexpected(RasterOperationError::InvalidArgument);
    for (std::size_t i = 0; i < image->argb.size(); ++i) {
        const auto pixel = image->argb[i];
        const double alpha = double((pixel >> 24U) & 255U);
        // Rec.709 encoded-channel weights provide a deterministic luminance mask.
        const double luminance = (0.2126 * ((pixel >> 16U) & 255U)
                                  + 0.7152 * ((pixel >> 8U) & 255U)
                                  + 0.0722 * (pixel & 255U)) / 255.0;
        const auto coverage = std::lround(alpha * (mode == BrushTipCaptureMode::Alpha ? 1.0 : 1.0 - luminance));
        result.tip.mask[i] = static_cast<std::byte>(coverage);
    }
    return result;
}
