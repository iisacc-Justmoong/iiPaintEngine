#include "RasterTransformOperations.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace {
// A prepared triangle contains only owned numerical data, never a caller pointer.
struct Triangle {
    std::array<DocumentPoint,3> destination;
    std::array<DocumentPoint,3> sourceUnit;
    double determinant;
};
struct PreparedMapping {
    RasterTransformKind kind;
    std::array<double,9> inverse{};
    std::vector<Triangle> triangles;
};
constexpr std::uint64_t maximumMeshTests = 128ULL * 1024 * 1024;
constexpr std::uint32_t maximumMeshSide = 65;

// Precompute the matrix inverse or mesh triangles and reject non-finite geometry.
bool prepare(const RasterTransformMapping &mapping, PreparedMapping &prepared)
{
    prepared.kind = mapping.kind;
    if (mapping.kind == RasterTransformKind::Matrix) {
        auto m = mapping.matrix;
        if (!std::ranges::all_of(m, [](double value) { return std::isfinite(value); })) return false;
        double scale = 0;
        for (const double value : m) scale=std::max(scale,std::abs(value));
        if (scale == 0) return false;
        // A homogeneous matrix is unchanged by a nonzero common scale.
        for (double &value : m) value/=scale;
        const double a=m[0], b=m[1], c=m[2], d=m[3], e=m[4], f=m[5], g=m[6], h=m[7], i=m[8];
        const double det = a*(e*i-f*h) - b*(d*i-f*g) + c*(d*h-e*g);
        if (!std::isfinite(det) || det == 0) return false;
        prepared.inverse = {(e*i-f*h)/det, (c*h-b*i)/det, (b*f-c*e)/det,
                            (f*g-d*i)/det, (a*i-c*g)/det, (c*d-a*f)/det,
                            (d*h-e*g)/det, (b*g-a*h)/det, (a*e-b*d)/det};
        return std::ranges::all_of(prepared.inverse, [](double value) { return std::isfinite(value); });
    }
    if (mapping.kind != RasterTransformKind::Mesh || mapping.columns < 2 || mapping.rows < 2
            || mapping.columns > maximumMeshSide || mapping.rows > maximumMeshSide
            || mapping.points.size() != std::size_t(mapping.columns) * mapping.rows) return false;
    for (const auto &p : mapping.points) if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    prepared.triangles.reserve(std::size_t(mapping.columns - 1) * (mapping.rows - 1) * 2);
    auto append = [&](std::array<DocumentPoint,3> dst, std::array<DocumentPoint,3> src) {
        const double det = (dst[1].y-dst[2].y)*(dst[0].x-dst[2].x)
                         + (dst[2].x-dst[1].x)*(dst[0].y-dst[2].y);
        if (!std::isfinite(det) || std::abs(det) <= 1e-12) return false;
        prepared.triangles.push_back({dst,src,det});
        return true;
    };
    for (std::uint32_t y = 0; y + 1 < mapping.rows; ++y) for (std::uint32_t x = 0; x + 1 < mapping.columns; ++x) {
        const auto index = std::size_t(y) * mapping.columns + x;
        const auto tl = mapping.points[index], tr = mapping.points[index+1];
        const auto bl = mapping.points[index+mapping.columns], br = mapping.points[index+mapping.columns+1];
        const double u0 = double(x)/(mapping.columns-1), u1 = double(x+1)/(mapping.columns-1);
        const double v0 = double(y)/(mapping.rows-1), v1 = double(y+1)/(mapping.rows-1);
        if (!append({tl,tr,bl},{{{u0,v0},{u1,v0},{u0,v1}}})
                || !append({tr,br,bl},{{{u1,v0},{u1,v1},{u0,v1}}})) return false;
    }
    return true;
}
// A projective pole across the source rectangle has no finite, continuous image.
bool finiteSource(const RasterTransformMapping &mapping, DevicePixelRect bounds)
{
    if (mapping.kind != RasterTransformKind::Matrix) return true;
    const double x0 = bounds.origin.x, y0 = bounds.origin.y;
    const double x1 = x0 + bounds.width, y1 = y0 + bounds.height;
    double scale=0;
    for (double coefficient : mapping.matrix) scale=std::max(scale,std::abs(coefficient));
    if (scale == 0 || !std::isfinite(scale)) return false;
    int sign = 0;
    for (auto p : {DocumentPoint{x0,y0},DocumentPoint{x1,y0},DocumentPoint{x0,y1},DocumentPoint{x1,y1}}) {
        const double w = (mapping.matrix[6]/scale)*p.x + (mapping.matrix[7]/scale)*p.y + mapping.matrix[8]/scale;
        if (!std::isfinite(w) || w == 0) return false;
        const int current = w > 0 ? 1 : -1;
        if (sign && sign != current) return false;
        sign = current;
    }
    return true;
}
// Reverse-map a pixel center. Overlapping triangles deliberately choose the first.
bool inversePoint(const PreparedMapping &mapping, DevicePixelRect source, double x, double y, double &sx, double &sy)
{
    if (mapping.kind == RasterTransformKind::Matrix) {
        const auto &m = mapping.inverse;
        const double denominator = m[6]*x + m[7]*y + m[8];
        if (!std::isfinite(denominator) || denominator == 0) return false;
        sx = (m[0]*x + m[1]*y + m[2])/denominator;
        sy = (m[3]*x + m[4]*y + m[5])/denominator;
        return std::isfinite(sx) && std::isfinite(sy);
    }
    for (const auto &t : mapping.triangles) {
        const auto &a=t.destination[0], &b=t.destination[1], &c=t.destination[2];
        const double u = ((b.y-c.y)*(x-c.x) + (c.x-b.x)*(y-c.y))/t.determinant;
        const double v = ((c.y-a.y)*(x-c.x) + (a.x-c.x)*(y-c.y))/t.determinant;
        const double w = 1-u-v;
        if (!std::isfinite(u) || !std::isfinite(v) || !std::isfinite(w)) continue;
        if (u < -1e-12 || v < -1e-12 || w < -1e-12) continue;
        const double nx = u*t.sourceUnit[0].x + v*t.sourceUnit[1].x + w*t.sourceUnit[2].x;
        const double ny = u*t.sourceUnit[0].y + v*t.sourceUnit[1].y + w*t.sourceUnit[2].y;
        sx = source.origin.x + nx*source.width;
        sy = source.origin.y + ny*source.height;
        return std::isfinite(sx) && std::isfinite(sy);
    }
    return false;
}
// Fetch local samples with zero padding; integer casts are limited to small extents.
template <typename T>
T localAt(const std::vector<T> &samples, DevicePixelRect bounds, int x, int y)
{
    if (x < 0 || y < 0 || x >= bounds.width || y >= bounds.height) return T{};
    return samples[std::size_t(y)*bounds.width + x];
}
template <typename T>
T nearest(const std::vector<T> &samples, DevicePixelRect bounds, double x, double y)
{
    const double lx=x-bounds.origin.x, ly=y-bounds.origin.y;
    if (!std::isfinite(lx) || !std::isfinite(ly) || lx < 0 || ly < 0 || lx >= bounds.width || ly >= bounds.height) return T{};
    return localAt(samples,bounds,static_cast<int>(std::floor(lx)),static_cast<int>(std::floor(ly)));
}
// Bilinear weights are computed at sample centers, with transparent exterior.
bool bilinearCoordinates(DevicePixelRect bounds, double x, double y, int &ix, int &iy, double &fx, double &fy)
{
    const double lx=x-bounds.origin.x-0.5, ly=y-bounds.origin.y-0.5;
    if (!std::isfinite(lx) || !std::isfinite(ly) || lx <= -1 || ly <= -1
            || lx >= bounds.width || ly >= bounds.height) return false;
    ix=static_cast<int>(std::floor(lx)); iy=static_cast<int>(std::floor(ly));
    fx=lx-ix; fy=ly-iy;
    return true;
}
std::uint8_t bilinearMask(const RasterSelectionData &source, double x, double y)
{
    // Coverage is a scalar and therefore needs no color-space conversion.
    int ix,iy; double fx,fy;
    if (!bilinearCoordinates(source.bounds,x,y,ix,iy,fx,fy)) return 0;
    double result=0;
    for (int dy=0;dy<2;++dy) for(int dx=0;dx<2;++dx)
        result += localAt(source.alpha,source.bounds,ix+dx,iy+dy) * (dx?fx:1-fx) * (dy?fy:1-fy);
    return static_cast<std::uint8_t>(std::clamp<long>(std::lround(result),0,255));
}
std::uint32_t bilinearImage(const RasterImageData &source, double x, double y)
{
    // Weight premultiplied channels so transparent hidden RGB cannot tint an edge.
    int ix,iy; double fx,fy;
    if (!bilinearCoordinates(source.bounds,x,y,ix,iy,fx,fy)) return 0;
    double alpha=0, red=0, green=0, blue=0;
    for (int dy=0;dy<2;++dy) for(int dx=0;dx<2;++dx) {
        const auto pixel=localAt(source.argb,source.bounds,ix+dx,iy+dy);
        const double weight=(dx?fx:1-fx)*(dy?fy:1-fy), a=double((pixel>>24U)&255U)*weight;
        alpha+=a; red+=double((pixel>>16U)&255U)*a; green+=double((pixel>>8U)&255U)*a; blue+=double(pixel&255U)*a;
    }
    const auto outputAlpha=std::clamp<long>(std::lround(alpha),0,255);
    if (!outputAlpha || alpha <= 0) return 0;
    return (std::uint32_t(outputAlpha)<<24U) | (std::uint32_t(std::clamp<long>(std::lround(red/alpha),0,255))<<16U)
          | (std::uint32_t(std::clamp<long>(std::lround(green/alpha),0,255))<<8U)
          | std::uint32_t(std::clamp<long>(std::lround(blue/alpha),0,255));
}
std::optional<RasterOperationError> prepareForImage(const RasterTransformMapping &mapping, DevicePixelRect source,
                                      DevicePixelRect output, TransformInterpolation interpolation, PreparedMapping &prepared)
{
    if (!rasterBoundsValid(source) || !rasterBoundsValid(output)
            || (interpolation != TransformInterpolation::Nearest && interpolation != TransformInterpolation::Bilinear))
        return RasterOperationError::InvalidArgument;
    if (!prepare(mapping,prepared) || !finiteSource(mapping,source)) return RasterOperationError::InvalidTransform;
    const auto count=std::uint64_t(output.width)*output.height;
    if (prepared.kind == RasterTransformKind::Mesh && count*prepared.triangles.size() > maximumMeshTests)
        return RasterOperationError::BudgetExceeded;
    return std::nullopt;
}
}

RasterResult<FreeTransformState> FreeTransformSession::execute(const FreeTransformState &state,
        RasterSessionAction action, const RasterTransformMapping *candidate) const
{
    if (action == RasterSessionAction::Begin) {
        if (state.active) return std::unexpected(RasterOperationError::InvalidState);
        PreparedMapping prepared;
        if (!candidate || !prepare(*candidate,prepared)) return std::unexpected(RasterOperationError::InvalidTransform);
        return FreeTransformState{true,*candidate,*candidate};
    }
    PreparedMapping original,current;
    if (!state.active || !prepare(state.original,original) || !prepare(state.current,current))
        return std::unexpected(RasterOperationError::InvalidState);
    auto result=state;
    switch (action) {
    case RasterSessionAction::Update: {
        PreparedMapping updated;
        if (!candidate || !prepare(*candidate,updated)) return std::unexpected(RasterOperationError::InvalidTransform);
        result.current=*candidate; break;
    }
    case RasterSessionAction::Commit: result.active=false; break;
    case RasterSessionAction::Cancel: result.current=result.original; result.active=false; break;
    default: return std::unexpected(RasterOperationError::InvalidArgument);
    }
    return result;
}
RasterResult<RasterSelectionData> SelectionTransformSession::execute(const RasterSelectionData &source,
        const RasterTransformMapping &mapping, DevicePixelRect outputBounds, TransformInterpolation interpolation) const
{
    if (!rasterSelectionValid(source)) return std::unexpected(RasterOperationError::InvalidArgument);
    PreparedMapping prepared;
    const auto error=prepareForImage(mapping,source.bounds,outputBounds,interpolation,prepared);
    if (error) return std::unexpected(*error);
    RasterSelectionData result{outputBounds,std::vector<std::uint8_t>(std::size_t(outputBounds.width)*outputBounds.height)};
    for (int y=0;y<outputBounds.height;++y) for(int x=0;x<outputBounds.width;++x) {
        double sx,sy;
        if (!inversePoint(prepared,source.bounds,double(outputBounds.origin.x)+x+0.5,
                          double(outputBounds.origin.y)+y+0.5,sx,sy)) continue;
        result.alpha[std::size_t(y)*outputBounds.width+x] = interpolation == TransformInterpolation::Nearest
                ? nearest(source.alpha,source.bounds,sx,sy) : bilinearMask(source,sx,sy);
    }
    return result;
}
RasterResult<RasterImageData> RasterTransformPreview::execute(const RasterImageData &source,
        const RasterTransformMapping &mapping, DevicePixelRect outputBounds, TransformInterpolation interpolation) const
{
    if (!rasterImageValid(source)) return std::unexpected(RasterOperationError::InvalidArgument);
    PreparedMapping prepared;
    const auto error=prepareForImage(mapping,source.bounds,outputBounds,interpolation,prepared);
    if (error) return std::unexpected(*error);
    RasterImageData result{outputBounds,std::vector<std::uint32_t>(std::size_t(outputBounds.width)*outputBounds.height)};
    for (int y=0;y<outputBounds.height;++y) for(int x=0;x<outputBounds.width;++x) {
        double sx,sy;
        if (!inversePoint(prepared,source.bounds,double(outputBounds.origin.x)+x+0.5,
                          double(outputBounds.origin.y)+y+0.5,sx,sy)) continue;
        result.argb[std::size_t(y)*outputBounds.width+x] = interpolation == TransformInterpolation::Nearest
                ? nearest(source.argb,source.bounds,sx,sy) : bilinearImage(source,sx,sy);
    }
    return result;
}
