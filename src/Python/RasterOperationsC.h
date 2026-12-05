#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#define IIP_RASTER_NOEXCEPT noexcept
#else
#define IIP_RASTER_NOEXCEPT
#endif

/* Views borrow buffers only for the synchronous call. Coordinates are absolute. */
typedef struct IIPRasterRect { int32_t x, y, width, height; } IIPRasterRect;
typedef struct IIPRasterPixels { IIPRasterRect bounds; const uint32_t *data; size_t count; } IIPRasterPixels;
typedef struct IIPRasterMask { IIPRasterRect bounds; const uint8_t *data; size_t count; } IIPRasterMask;
typedef struct IIPRasterMapping {
    int kind; /* 0 matrix, 1 mesh */
    double matrix[9];
    uint32_t columns, rows;
    const double *points; /* interleaved x,y */
    size_t point_values;
} IIPRasterMapping;

enum IIPRasterOperation {
    IIP_RASTER_SNAPSHOT=1, IIP_RASTER_REFINEMENT=2, IIP_RASTER_MORPHOLOGY=3,
    IIP_RASTER_GROW=4, IIP_RASTER_SIMILAR=5, IIP_RASTER_SELECTION_TRANSFORM=6,
    IIP_RASTER_CUT=7, IIP_RASTER_CLEAR=8, IIP_RASTER_PASTE=9, IIP_RASTER_FILL=10,
    IIP_RASTER_STROKE=11, IIP_RASTER_FADE=12, IIP_RASTER_FREE_TRANSFORM=13,
    IIP_RASTER_PREVIEW=14, IIP_RASTER_COMMIT=15, IIP_RASTER_BRUSH_CAPTURE=16,
    IIP_RASTER_SELECTION_COLOR_EXPANSION=17
};

/* Explicit request values. Unused fields are zero. Session action 0..3 means
   Begin, Update, Commit, Cancel. No supplied data is retained or modified.

   SNAPSHOT: bounds is output, mode 0 inactive/1 rectangle/2 mask, rectangle is
   x,y,width,height, mask is a finite selection, feather is radius, flag inverts.
   REFINEMENT: flag is active, mask is current, original_mask is the initial
   value and candidate_mask is required for Begin/Update.
   MORPHOLOGY: mask, radius, mode 0 grow/1 shrink/2 inner border.
   GROW: image, seed x,y, tolerance 0..255, mode 4/8 connectivity.
   SIMILAR: image, color and tolerance 0..255.
   SELECTION_COLOR_EXPANSION: image, mask, amount normalized tolerance 0..1,
   flag 0 straight or 1 premultiplied RGBA, mode 0 similar or 4/8 contiguous
   connectivity, radius maximum unique seed colors, and color maximum color
   bucket probes/comparisons; both limits must be positive.
   SELECTION_TRANSFORM: mask, mapping, bounds, mode 0 nearest/1 bilinear.
   CUT/CLEAR: image and mask. PASTE: image target, other clipboard, x,y
   placement and amount opacity. FILL: image, mask, color and amount opacity.
   STROKE: image, mask, radius, color and amount opacity. FADE: image before,
   other after and amount. FREE_TRANSFORM: flag active, mapping current,
   original_mapping and candidate_mapping for Begin/Update.
   PREVIEW: image, mapping, bounds, mode 0 nearest/1 bilinear. COMMIT: image
   target, other preview, optional mask when flag is nonzero, amount opacity.
   BRUSH_CAPTURE: preset bytes, optional image when flag is nonzero, mode 0
   alpha/1 alpha times inverted encoded luminance. */
typedef struct IIPRasterRequest {
    int operation, action, flag, mode;
    uint32_t radius, color, tolerance;
    double amount, feather;
    double rectangle[4];
    IIPRasterRect bounds;
    int32_t x, y;
    IIPRasterPixels image, other;
    IIPRasterMask mask, original_mask, candidate_mask;
    IIPRasterMapping mapping, original_mapping, candidate_mapping;
    const char *preset;
    size_t preset_size;
} IIPRasterRequest;

/* Every non-null returned buffer is separately owned by the result and released
   by iip_raster_result_free. Failure zeros the result and returns an IIPStatus.
   Image operations return pixels/bounds/count; patches additionally return
   before; CUT also returns extra_pixels/extra_bounds/extra_count. Selection
   operations return mask/bounds/count; REFINEMENT additionally returns the
   original mask and active flag. FREE_TRANSFORM returns active. BRUSH_CAPTURE
   returns data/data_size. Free an existing result before reusing its storage. */
typedef struct IIPRasterResult {
    IIPRasterRect bounds, original_bounds, extra_bounds;
    uint32_t *before, *pixels, *extra_pixels;
    uint8_t *mask, *original_mask;
    size_t count, original_count, extra_count;
    unsigned char *data;
    size_t data_size;
    int active;
} IIPRasterResult;

/* Execute one operation without host I/O; diagnostic text is length-limited. */
int iip_raster_execute(const IIPRasterRequest *request, IIPRasterResult *result,
                       char *error, size_t error_capacity) IIP_RASTER_NOEXCEPT;
/* Execute one bounded selection neighborhood operation: 1 is a centered
   border, 2 is median smoothing. The input is borrowed for this call only;
   result buffers are owned by the caller and freed with iip_raster_result_free.
   The three explicit limits use the C++ budget units and include bridge buffer
   payloads in the scratch-byte limit. Existing request layouts are unchanged. */
int iip_selection_neighborhood_execute(int operation, const IIPRasterMask *selection,
    uint32_t parameter, uint64_t maximum_pixels, uint64_t maximum_operations,
    uint64_t maximum_scratch_bytes, IIPRasterResult *result,
    char *error, size_t error_capacity) IIP_RASTER_NOEXCEPT;
/* Free all returned buffers, reset the result, and accept null/repeated calls. */
void iip_raster_result_free(IIPRasterResult *result) IIP_RASTER_NOEXCEPT;
#ifdef __cplusplus
}
#endif
#undef IIP_RASTER_NOEXCEPT
