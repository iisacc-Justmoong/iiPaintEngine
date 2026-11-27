#include "PaintEngineC.h"

#include "Application/BitmapPaintSession.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
// The adapter supplies the file interface without accessing the host filesystem.
class MemoryFileIO final : public BitmapFileIO {
public:
    // The last complete encoded image is owned by this provider, not by the host filesystem.
    Bytes contents;

    // Return a copy because BitmapFileIO transfers ownership to the reader.
    std::expected<Bytes, std::string> read(const std::filesystem::path &, std::size_t maximum) override
    {
        if (contents.size() > maximum) return std::unexpected("Encoded image exceeds the byte limit.");
        return contents;
    }

    // Build a replacement before publishing it so a failed allocation preserves the prior image.
    std::expected<void, std::string> write(const std::filesystem::path &, std::span<const unsigned char> bytes) override
    {
        Bytes replacement(bytes.begin(), bytes.end());
        contents.swap(replacement);
        return {};
    }
};

// Copy a diagnostic without allocating or writing past the supplied buffer.
void copyError(char *destination, std::size_t capacity, std::string_view message) noexcept
{
    if (!destination || capacity == 0) return;
    const auto length = std::min(message.size(), capacity - 1);
    if (length) std::memcpy(destination, message.data(), length);
    destination[length] = '\0';
}

// Translate every C++ exception before returning across the C ABI boundary.
template <typename Function>
int protect(char *error, std::size_t capacity, Function &&function) noexcept
{
    copyError(error, capacity, {});
    try {
        return function();
    } catch (const std::bad_alloc &) {
        copyError(error, capacity, "Out of memory.");
        return IIP_OUT_OF_MEMORY;
    } catch (const std::exception &exception) {
        copyError(error, capacity, exception.what());
        return IIP_ENGINE_ERROR;
    } catch (...) {
        copyError(error, capacity, "Unknown native engine error.");
        return IIP_ENGINE_ERROR;
    }
}

// Return an explicit failure and preserve the supplied diagnostic.
int failure(int status, char *error, std::size_t capacity, std::string_view message) noexcept
{
    copyError(error, capacity, message);
    return status;
}

// Translate optional C limits into the same policies used by native sessions.
RasterEventLimits rasterLimits(const IIPLimits *limits) noexcept
{
    return limits ? RasterEventLimits{limits->max_dabs_per_event, limits->max_projected_pixels}
                  : RasterEventLimits{};
}

// Undo and redo share the session's retained-byte and entry budgets.
BitmapPaintHistoryLimits historyLimits(const IIPLimits *limits) noexcept
{
    return limits ? BitmapPaintHistoryLimits{limits->max_history_bytes, limits->max_history_entries}
                  : BitmapPaintHistoryLimits{};
}

// Copy a native output into one C-owned allocation, including embedded zero bytes.
void copyOutput(std::span<const unsigned char> input, unsigned char **bytes, std::size_t *size)
{
    if (input.empty()) return;
    auto *output = static_cast<unsigned char *>(std::malloc(input.size()));
    if (!output) throw std::bad_alloc();
    std::memcpy(output, input.data(), input.size());
    *bytes = output;
    *size = input.size();
}

// Preserve budget errors distinctly while providing the native engine diagnostic.
int copyUpdate(const BitmapPaintUpdate &input, IIPPaintUpdate *output, char *error, std::size_t capacity)
{
    *output = {input.committed, input.strokeActive, input.dirtyBounds.origin.x, input.dirtyBounds.origin.y,
               input.dirtyBounds.width, input.dirtyBounds.height};
    if (!input.accepted) {
        const auto status = input.code == EngineErrorCode::BudgetExceeded ? IIP_BUDGET_EXCEEDED
                : input.code == EngineErrorCode::IoFailure ? IIP_IO_FAILURE : IIP_ENGINE_ERROR;
        return failure(status, error, capacity, input.error);
    }
    return IIP_OK;
}
} // namespace

// One owner keeps the in-memory provider alive for exactly the native session lifetime.
struct IIPPaintSession {
    std::shared_ptr<MemoryFileIO> io;
    BitmapPaintSession paint;

    // Bind a session to its provider and both caller-selected work policies.
    explicit IIPPaintSession(const IIPLimits *limits)
        : io(std::make_shared<MemoryFileIO>()), paint(io, rasterLimits(limits), historyLimits(limits)) {}
};

extern "C" {
// Let consumers reject an incompatible native library before passing any structs.
uint32_t iip_abi_version(void) noexcept { return 1; }

// Publish the opaque handle only after the complete in-memory bitmap is created.
int iip_paint_create(int32_t width, int32_t height, uint32_t clear_argb, const IIPLimits *limits,
                     IIPPaintSession **output, char *error, size_t capacity) noexcept
{
    if (output) *output = nullptr;
    return protect(error, capacity, [&]() -> int {
        if (!output) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing session output.");
        auto session = std::make_unique<IIPPaintSession>(limits);
        if (!session->paint.createFile("image.png", width, height, "png", clear_argb))
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        *output = session.release();
        return IIP_OK;
    });
}

// Borrow the input for this call and publish only a successfully decoded session.
int iip_paint_open(const unsigned char *bytes, size_t size, const IIPLimits *limits,
                   IIPPaintSession **output, char *error, size_t capacity) noexcept
{
    if (output) *output = nullptr;
    return protect(error, capacity, [&]() -> int {
        if (!output || (!bytes && size) || size > maxBitmapEncodedBytes)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Invalid encoded image input.");
        auto session = std::make_unique<IIPPaintSession>(limits);
        if (size) session->io->contents.assign(bytes, bytes + size);
        if (!session->paint.openFile("image"))
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        *output = session.release();
        return IIP_OK;
    });
}

// Destroying a null pointer is safe; the provider outlives its contained paint session.
void iip_paint_destroy(IIPPaintSession *session) noexcept { delete session; }

// Return stable dimensions without exposing references to C++ objects.
int iip_paint_dimensions(const IIPPaintSession *session, int32_t *width, int32_t *height,
                         char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session || !width || !height)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing dimensions argument.");
        *width = session->paint.file().width();
        *height = session->paint.file().height();
        return IIP_OK;
    });
}

// Validate the candidate preset before applying color and eraser selections.
int iip_paint_set_brush(IIPPaintSession *session, float size, float opacity, float hardness,
                        float flow, uint32_t color, int eraser, char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing paint session.");
        auto preset = session->paint.brushPreset();
        preset.size = size;
        preset.opacity = opacity;
        preset.hardness = hardness;
        preset.flow = flow;
        if (!session->paint.setBrushPreset(preset, false))
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        session->paint.setBrushColor(color);
        session->paint.setEraserMode(eraser != 0);
        return IIP_OK;
    });
}

// Bound the encoded data before the native parser allocates its own string.
int iip_paint_set_preset(IIPPaintSession *session, const char *bytes, size_t size,
                         char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session || (!bytes && size) || size > 40U * 1024 * 1024)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Invalid preset input.");
        const std::string_view payload = size ? std::string_view(bytes, size) : std::string_view{};
        if (!session->paint.setBrushPresetData(payload, false))
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        return IIP_OK;
    });
}

// Transfer an independent byte buffer only after serialization has succeeded.
int iip_paint_get_preset(const IIPPaintSession *session, unsigned char **bytes, size_t *size,
                         char *error, size_t capacity) noexcept
{
    if (bytes) *bytes = nullptr;
    if (size) *size = 0;
    return protect(error, capacity, [&]() -> int {
        if (!session || !bytes || !size)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing preset output.");
        const auto payload = session->paint.brushPresetData();
        copyOutput({reinterpret_cast<const unsigned char *>(payload.data()), payload.size()}, bytes, size);
        return IIP_OK;
    });
}

// Translate the small C tablet event into the engine's streaming pointer contract.
int iip_paint_event(IIPPaintSession *session, const IIPPointerEvent *event, IIPPaintUpdate *update,
                    char *error, size_t capacity) noexcept
{
    if (update) *update = {};
    return protect(error, capacity, [&]() -> int {
        if (!session || !event || !update || event->phase < 0 || event->phase > 3)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Invalid pointer event argument.");
        PointerEvent native;
        native.device = PointerDeviceKind::Tablet;
        native.tool = PointerToolKind::Pen;
        native.phase = static_cast<PointerEventPhase>(event->phase);
        native.documentPosition = {event->x, event->y};
        native.time = event->time;
        native.pressure = event->pressure;
        native.primaryButtonDown = event->phase == 0 || event->phase == 1;
        native.button = native.primaryButtonDown ? PointerButton::Primary : PointerButton::None;
        return copyUpdate(session->paint.processPointerEvent(native), update, error, capacity);
    });
}

// Forward caller-supplied time and return the same dirty rectangle as native input.
int iip_paint_advance_time(IIPPaintSession *session, double seconds, IIPPaintUpdate *update,
                           char *error, size_t capacity) noexcept
{
    if (update) *update = {};
    return protect(error, capacity, [&]() -> int {
        if (!session || !update) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing time event argument.");
        return copyUpdate(session->paint.advanceTime(seconds), update, error, capacity);
    });
}

// Cancel restores stroke-start pixels and resets the native streaming input state.
int iip_paint_cancel(IIPPaintSession *session, char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing paint session.");
        session->paint.cancelStroke();
        return IIP_OK;
    });
}

// Use the native undoable fill and retain its failure semantics.
int iip_paint_clear(IIPPaintSession *session, uint32_t argb, char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing paint session.");
        if (!session->paint.clear(argb)) return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        return IIP_OK;
    });
}

// Call the native history operation even when empty, because it cancels an active stroke.
int iip_paint_history(IIPPaintSession *session, int redo, char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing paint session.");
        const bool available = redo ? session->paint.canRedo() : session->paint.canUndo();
        const bool applied = redo ? session->paint.redo() : session->paint.undo();
        if (!available) return IIP_NO_HISTORY;
        if (!applied)
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        return IIP_OK;
    });
}

// Verify capacity before copying so a short destination stays untouched.
int iip_paint_copy_pixels(const IIPPaintSession *session, int preview, uint32_t *pixels, size_t capacity_pixels,
                          char *error, size_t capacity) noexcept
{
    return protect(error, capacity, [&]() -> int {
        if (!session) return failure(IIP_INVALID_ARGUMENT, error, capacity, "Missing paint session.");
        (void)preview; // Both compatibility modes now expose the same live bitmap.
        const auto &source = session->paint.file().pixels();
        if ((!pixels && !source.pixels.empty()) || capacity_pixels < source.pixels.size())
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Pixel output buffer is too small.");
        std::copy(source.pixels.begin(), source.pixels.end(), pixels);
        return IIP_OK;
    });
}

// Encode into the private provider, then return a separately owned copy to C.
int iip_paint_encode(IIPPaintSession *session, const char *format, size_t format_size,
                     unsigned char **bytes, size_t *size, char *error, size_t capacity) noexcept
{
    if (bytes) *bytes = nullptr;
    if (size) *size = 0;
    return protect(error, capacity, [&]() -> int {
        if (!session || !format || format_size == 0 || format_size > 16 || !bytes || !size
                || std::string_view(format, format_size).find('\0') != std::string_view::npos)
            return failure(IIP_INVALID_ARGUMENT, error, capacity, "Invalid image format or output.");
        const std::string name(format, format_size);
        if (!session->paint.saveAs("image." + name, name))
            return failure(IIP_ENGINE_ERROR, error, capacity, session->paint.lastError());
        copyOutput(session->io->contents, bytes, size);
        return IIP_OK;
    });
}

// Match the allocation routine used for both preset and encoded image buffers.
void iip_buffer_free(void *bytes) noexcept { std::free(bytes); }
} // extern "C"
