#ifndef YTM_H
#define YTM_H

#include <stdbool.h>
#include <stddef.h>

// YouTube Music client via SonixBridge-YTM (ultra-lightweight companion).
//
// Memory-optimized structs: thumbnail URLs are deterministic (/thumb/<id>), so
// we never store redundant 512-byte URL strings per track or playlist row.
// Every network function blocks; call only from worker threads.

#define YTM_ID_MAX 32
#define YTM_PLAYLIST_ID_MAX 80
#define YTM_TITLE_MAX 128
#define YTM_NAME_MAX 96
#define YTM_URL_MAX 512

typedef enum {
	YTM_QUALITY_M4A = 0,  // itag 140 AAC-LC 128 kbps (.m4a, native via libfdk-aac)
	YTM_QUALITY_OPUS = 1, // itag 251 Opus ~160 kbps (.ogg remux via bridge ffmpeg)
} ytm_quality_t;

typedef struct {
	char id[YTM_ID_MAX];
	char title[YTM_TITLE_MAX];
	char artist[YTM_NAME_MAX];
	char album[YTM_TITLE_MAX];
	int duration; // seconds
	bool liked;
} ytm_track_t;

typedef struct {
	char id[YTM_PLAYLIST_ID_MAX];
	char title[YTM_TITLE_MAX];
	char subtitle[YTM_NAME_MAX];
	int count;
} ytm_playlist_t;

typedef struct {
	bool ok;
	bool auth;
	bool mock;
	bool ffmpeg;
	bool token_required;
	char version[24];
	char ytdlp[24];
} ytm_health_t;

void ytm_init(void);
bool ytm_valid_id(const char *id);

bool ytm_configured(void);
const char *ytm_get_bridge_url(void);
void ytm_set_bridge_url(const char *url);
// Saved/preset IP (persisted in device_config.ini for 1-tap auto-connect).
const char *ytm_get_saved_url(void);
void ytm_set_saved_url(const char *url);
// Strips http:// and :8765 for compact IP editing in the UI.
void ytm_format_short_host(const char *full_url, char *out, size_t size);
const char *ytm_get_token(void);
void ytm_set_token(const char *token);
int ytm_get_quality(void);
void ytm_set_quality(int quality);
const char *ytm_quality_label(int quality);
const char *ytm_expected_ext(int quality);

const char *ytm_last_error(void);

bool ytm_check_health(ytm_health_t *out);
bool ytm_get_home(ytm_track_t *out, int max, int *count);
bool ytm_get_playlists(ytm_playlist_t *out, int max, int *count);
bool ytm_get_playlist_tracks(const char *playlist_id, int offset, int limit, ytm_track_t *out, int max, int *count,
							 bool *more);
bool ytm_get_radio(const char *video_id, int limit, ytm_track_t *out, int max, int *count);
bool ytm_get_radio_filtered(const char *video_id, int limit, const char *exclude_csv, ytm_track_t *out, int max,
							int *count);
bool ytm_search_songs(const char *query, int limit, ytm_track_t *out, int max, int *count);
bool ytm_set_like(const char *video_id, bool like);

void ytm_stream_url(const char *video_id, int quality, char *out, size_t size);
void ytm_thumb_url(const char *video_id, char *out, size_t size);

#endif /* YTM_H */
