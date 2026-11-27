#pragma once
#include "BitmapFile/BitmapFile.h"
#include "BitmapFile/BitmapPixelDelta.h"
#include "Brush/BrushResolve.h"
#include "Core/EngineError.h"
#include "History/RasterEditHistory.h"
#include "Input/InputStrokeBuilder.h"
#include "Render/DirtyRegion.h"
#include "Stroke/Rasterizer.h"
#include <cstddef>
#include <deque>
#include <expected>
#include <optional>

// Reports both event acceptance and edit commitment. IoFailure may accompany a committed edit:
// its pixels and undo entry are retained even though automatic file publication failed.
struct BitmapPaintUpdate {
    bool accepted = false;
    bool committed = false;
    bool strokeActive = false;
    DevicePixelRect dirtyBounds{};
    std::string error;
    // On IoFailure a committed edit remains in memory and undo history; the file was not published.
    EngineErrorCode code = EngineErrorCode::None;
};

// One retention policy covers Undo and Redo together. A zero limit rejects nonempty edits.
struct BitmapPaintHistoryLimits {
    std::size_t maximumBytes = RasterHistoryLimits{}.maximumBytes;
    std::size_t maximumEntries = RasterHistoryLimits{}.maximumEntries;
};

// The session owns pixels and scalar input state. It retains no input path or replay log.
class BitmapPaintSession final {
public:
    explicit BitmapPaintSession(std::shared_ptr<BitmapFileIO> io = {}) noexcept : m_file(std::move(io)) {}
    // Retains this event policy when opening or creating another bitmap.
    BitmapPaintSession(std::shared_ptr<BitmapFileIO> io, RasterEventLimits limits) noexcept
        : m_file(std::move(io)), m_limits(limits) {}
    // Retains both policies when opening or creating another bitmap.
    BitmapPaintSession(std::shared_ptr<BitmapFileIO> io, RasterEventLimits limits,
                       BitmapPaintHistoryLimits historyLimits) noexcept
        : m_file(std::move(io)), m_limits(limits), m_historyLimits(historyLimits) {}
    bool createFile(const std::filesystem::path &path, int width, int height,
                    std::string_view format = "png", std::uint32_t clearArgb = 0);
    bool openFile(const std::filesystem::path &path);
    // Save the current live pixels, including an unfinished stroke. A later cancellation marks
    // the bitmap modified when restoring pixels makes it differ from the saved file.
    bool save(const BitmapFileWriteOptions &options = {});
    bool saveAs(const std::filesystem::path &path, std::string_view format = {},
                const BitmapFileWriteOptions &options = {});
    void closeFile();
    const BitmapFile &file() const;
    // Compatibility view of the live bitmap; it aliases file().pixels() during and between strokes.
    const RasterLayer &previewPixels() const;
    const BrushPreset &brushPreset() const;
    bool setBrushPreset(const BrushPreset &preset, bool preserveProtectedTexture = true);
    bool setBrushPresetData(std::string_view payload, bool preserveProtectedTexture = true);
    std::string brushPresetData() const;
    void setBrushColor(std::uint32_t argb);
    void setEraserMode(bool enabled);
    bool strokeActive() const;
    // Apply each accepted event to live bitmap pixels. A changed release records undo and
    // synchronously saves with default write options; inspect both accepted and committed.
    BitmapPaintUpdate processPointerEvent(const PointerEvent &event);
    BitmapPaintUpdate advanceTime(double monotonicSeconds);
    void cancelStroke();
    bool undo();
    bool redo();
    bool canUndo() const;
    bool canRedo() const;
    // Exact retained delta payload and entry bytes across the cursor, as used by the session budget.
    [[nodiscard]] RasterHistoryStatistics historyStatistics() const noexcept;
    // An undoable fill. A rejected history entry leaves the open bitmap and active stroke intact.
    bool clear(std::uint32_t argb = 0);
    const std::string &lastError() const;

private:
    BitmapFile m_file;
    RasterEventLimits m_limits;
    BitmapPaintHistoryLimits m_historyLimits;
    BrushPreset m_preset;
    std::uint32_t m_color = 0xFF000000U;
    bool m_eraser = false;
    std::uint64_t m_presetRevision = 0, m_activePresetRevision = 0;
    std::uint32_t m_nextSeed = 1;
    BrushState m_activeBrush;
    InputStrokeBuilder m_input;
    RasterDabStream m_stream;
    StrokeCompositeBuffer m_pending; // Reused per-stroke coverage and color accumulation.
    RasterLayer m_strokeStart; // Snapshot for stroke compositing, cancellation and undo delta.
    DevicePixelRect m_dirty{};
    bool m_strokeTransaction = false;
    bool m_modifiedOnRollback = false;
    // The cursor divides the applied prefix from the redo suffix. Queue storage is allocated on first edit.
    std::optional<std::deque<BitmapPixelDelta>> m_history;
    std::size_t m_historyCursor = 0;
    std::size_t m_historyBytes = 0;
    std::string m_error;
    enum class EditApplication { AlreadyApplied, ApplyAfterCancellingStroke };
    // Check and record a reversible edit before retiring any previous history.
    EngineErrorCode applyEdit(std::expected<BitmapPixelDelta, EngineErrorCode> delta,
                              EditApplication application);
    // A zero entry allowance also prevents allocating a nonempty delta.
    [[nodiscard]] std::size_t historyEntryBudget() const noexcept;
    // Record the completed live edit and save it, or restore its pixels if history cannot be recorded.
    void finishStroke(BitmapPaintUpdate &result);
    // Allocate buffers for a newly opened bitmap. Normal strokes reuse their storage.
    void initializePixels();
    // Copy the current bitmap into the stroke-start snapshot after commit or a history edit.
    void synchronizeStrokeStart(DevicePixelRect bounds) noexcept;
    // Record whether a successful explicit save differs from the stroke-start snapshot.
    void noteSavedStrokePixels() noexcept;
    // Zero touched accumulation and optionally roll back the actual bitmap.
    void resetStrokePixels(bool restoreBitmap) noexcept;
    // Prepares a fully checked event. A replacement brush is consumed only on accepted stroke start.
    BitmapPaintUpdate appendPoint(const StrokePoint &point, bool finish, BrushState *startingBrush = nullptr);
    // Apply the same delta when moving the cursor in either direction.
    bool stepHistory(bool forward);
};
