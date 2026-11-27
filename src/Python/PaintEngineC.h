#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#define IIP_NOEXCEPT noexcept
#else
#define IIP_NOEXCEPT
#endif

/* Opaque, single-owner bitmap session. Calls for one handle must be serialized. */
typedef struct IIPPaintSession IIPPaintSession;

/* Stable result values; diagnostic text is copied to the caller's error buffer. */
enum IIPStatus {
    IIP_OK = 0,
    IIP_INVALID_ARGUMENT = 1,
    IIP_ENGINE_ERROR = 2,
    IIP_BUDGET_EXCEEDED = 3,
    IIP_NO_HISTORY = 4,
    IIP_OUT_OF_MEMORY = 5,
    IIP_IO_FAILURE = 6
};

/* Event and undo/redo limits. A null limits pointer selects the C++ defaults. */
typedef struct IIPLimits {
    size_t max_dabs_per_event;
    size_t max_projected_pixels;
    size_t max_history_bytes;
    size_t max_history_entries;
} IIPLimits;

/* Tablet input in document pixels; phase is 0 press, 1 move, 2 release, 3 cancel. */
typedef struct IIPPointerEvent {
    double x, y, time, pressure;
    int phase;
} IIPPointerEvent;

/* Accepted event result and clipped dirty rectangle in document pixels. */
typedef struct IIPPaintUpdate {
    int committed, stroke_active;
    int32_t dirty_x, dirty_y, dirty_width, dirty_height;
} IIPPaintUpdate;

/* Return the ABI revision expected by the companion Python module. */
uint32_t iip_abi_version(void) IIP_NOEXCEPT;
/* Create an in-memory bitmap; on failure *output is null and no file is written. */
int iip_paint_create(int32_t width, int32_t height, uint32_t clear_argb, const IIPLimits *limits,
                     IIPPaintSession **output, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Decode owned input bytes into an in-memory session; the caller may release them on return. */
int iip_paint_open(const unsigned char *bytes, size_t size, const IIPLimits *limits,
                   IIPPaintSession **output, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Destroy a session and its image, history and in-memory encoded bytes. Null is allowed. */
void iip_paint_destroy(IIPPaintSession *session) IIP_NOEXCEPT;
/* Copy the immutable bitmap dimensions into caller-owned integers. */
int iip_paint_dimensions(const IIPPaintSession *session, int32_t *width, int32_t *height,
                         char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Configure a basic brush atomically; remaining preset options are preserved. */
int iip_paint_set_brush(IIPPaintSession *session, float size, float opacity, float hardness,
                        float flow, uint32_t color, int eraser, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Replace brush settings from a length-delimited native preset without changing them on failure. */
int iip_paint_set_preset(IIPPaintSession *session, const char *bytes, size_t size,
                         char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Copy the current native preset into an allocated byte buffer released by iip_buffer_free. */
int iip_paint_get_preset(const IIPPaintSession *session, unsigned char **bytes, size_t *size,
                         char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Process one event; I/O failure can accompany a committed edit described in update. */
int iip_paint_event(IIPPaintSession *session, const IIPPointerEvent *event, IIPPaintUpdate *update,
                    char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Feed a monotonic time event to an active time-based brush. */
int iip_paint_advance_time(IIPPaintSession *session, double seconds, IIPPaintUpdate *update,
                           char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Cancel an unfinished stroke and restore the bitmap's stroke-start pixels. */
int iip_paint_cancel(IIPPaintSession *session, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Fill the bitmap as an undoable operation; a rejected fill preserves the document. */
int iip_paint_clear(IIPPaintSession *session, uint32_t argb, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Move the history cursor; redo is nonzero for redo. IIP_NO_HISTORY means no step exists. */
int iip_paint_history(IIPPaintSession *session, int redo, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Copy live row-major ARGB32 words into capacity >= width * height; preview is retained as a compatibility argument. */
int iip_paint_copy_pixels(const IIPPaintSession *session, int preview, uint32_t *pixels, size_t capacity,
                          char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Encode current bitmap pixels in a native writer format into an owned byte buffer. */
int iip_paint_encode(IIPPaintSession *session, const char *format, size_t format_size,
                     unsigned char **bytes, size_t *size, char *error, size_t error_capacity) IIP_NOEXCEPT;
/* Release a byte buffer produced by this interface. Null is allowed. */
void iip_buffer_free(void *bytes) IIP_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef IIP_NOEXCEPT
