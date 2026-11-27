#pragma once

#include "Brush/BrushPreset.h"
#include "Core/RasterData.h"

// Convert a source image into tip coverage from alpha or dark-pixel luminance.
enum class BrushTipCaptureMode { Alpha, InvertedLuminance };
// Capture all caller-owned brush settings, optionally replacing the tip from pixels.
class BrushPresetCapture final {
public:
    // A null image copies the complete preset. Capturing pixels clears the tip
    // sequence because an existing sequence overrides the individual tip.
    [[nodiscard]] RasterResult<BrushPreset> execute(const BrushPreset &preset,
            const RasterImageData *image = nullptr, BrushTipCaptureMode mode = BrushTipCaptureMode::Alpha) const;
};
