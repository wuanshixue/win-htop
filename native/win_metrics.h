#ifndef WIN_METRICS_H
#define WIN_METRICS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Start background Win32 telemetry thread (150ms baseline, then interval_ms clamped 250..10000).
 * max_procs defaults to 120 (clamped 1..500). Returns 1 on success, 0 on failure. */
int win_metrics_start(int interval_ms, int max_procs);

/* Signal telemetry thread to stop, join cleanly, and release all Win32/PDH/NVML/DXGI/heap resources. */
void win_metrics_stop(void);

/* If a fresh JSON snapshot is ready, swap into reader buffer, reset read offset to 0,
 * and return byte length (> 0). Otherwise return 0. */
int win_metrics_take_snapshot(void);

/* Read next 4 little-endian bytes from the active reader buffer into an int32 (0-padded on tail).
 * Advances read offset by 4. Returns 0 if past end. */
int win_metrics_read_u32(void);

#ifdef __cplusplus
}
#endif

#endif /* WIN_METRICS_H */
