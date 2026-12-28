#ifndef YTMCACHE_H
#define YTMCACHE_H

#include <stdbool.h>
#include <stddef.h>

#include "src/system/streaming/ytm.h"

// YouTube Music SD card cache in `.local/ytm-cache`, sharing the single
// device download arbiter (streamturn.h) with Tidal, Qobuz, and Plex.
//
// Files are keyed by `<videoId>.<ext>` (`m4a` native AAC or `ogg` Opus) with
// atomic `<path>.tags` and `<videoId>.jpg` sidecars for Now Playing and
// fully offline browsing without a bridge connection.

#define YTMCACHE_DIR ".local/ytm-cache"
#define YTMCACHE_MAX_BYTES (1024L * 1024L * 1024L)		   // 1 GB LRU cap
#define YTMCACHE_MIN_FREE_BYTES (500ULL * 1024ULL * 1024ULL) // 500 MB SD floor

void ytmcache_set_root(const char *sd_root);
bool ytmcache_ready(void);
const char *ytmcache_dir(void);

void ytmcache_path(const char *video_id, const char *ext, char *out, size_t size);
bool ytmcache_has(const char *video_id, const char *ext, char *out, size_t size);
bool ytmcache_find(const char *video_id, char *out, size_t size);

// Starts downloading `track` into the cache, waits until STREAM_PREBUFFER bytes
// (or EOF) are ready, and finishes in background via growfile semantics.
bool ytmcache_start(const ytm_track_t *track, int quality, char *out, size_t size);

// Blocking full download used by Overnight Sync and auto-prefetch.
bool ytmcache_download_full(const ytm_track_t *track, int quality);

// Reads completed offline tracks & sidecar `.tags` metadata (works with Wi-Fi OFF).
int ytmcache_list_offline(ytm_track_t *out, int max);

// Returns cached audio track count and total bytes used (audio + sidecars).
void ytmcache_stats(int *count_out, unsigned long long *bytes_out);

void ytmcache_abandon_all(void);
void ytmcache_clear(void);
bool ytmcache_owns(const char *path);
bool ytmcache_id_from_path(const char *path, char *out, size_t size);
const char *ytmcache_last_error(void);

void ytmcache_write_sidecars(const char *video_id, const char *ext, const char *title, const char *artist,
							 const char *album, const char *thumb_url);

#endif /* YTMCACHE_H */
