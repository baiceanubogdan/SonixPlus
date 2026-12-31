#include "ytmpage.h"

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/decode/growfile.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playlist.h"
#include "src/system/streaming/streamturn.h"
#include "src/system/streaming/ytm.h"
#include "src/system/streaming/ytmcache.h"

extern const lv_image_dsc_t icon_ytm_hero;

#define YTM_RED lv_color_make(235, 18, 56)
#define YTM_GREEN lv_color_make(62, 198, 122)
#define YTM_BLUE lv_color_make(84, 158, 255)
#define YTM_AMBER lv_color_make(235, 160, 40)
#define YTM_MUTED lv_color_make(156, 158, 168)
#define YTM_BTN_DARK lv_color_make(46, 48, 56)

#define YTM_MAX_TRACKS 30
#define YTM_MAX_PLAYLISTS 24
#define YTM_THREAD_STACK_BYTES (256 * 1024)

static inline void ui_trim_heap(void) {
#ifdef __GLIBC__
	malloc_trim(0);
#endif
}

static size_t ytm_ui_stack_size(void) {
	size_t s = YTM_THREAD_STACK_BYTES;
#ifdef PTHREAD_STACK_MIN
	if (s < (size_t)PTHREAD_STACK_MIN) {
		s = (size_t)PTHREAD_STACK_MIN;
	}
#endif
	return s;
}

static gui_config_t *g_cfg;

lv_obj_t *ytm_screen;
static lv_obj_t *ytm_list_screen;
static lv_obj_t *ytm_setup_screen;
static lv_obj_t *ytm_search_screen;

// Hub progressive-disclosure containers (clean onboarding vs connected hub)
static lv_obj_t *hub_onboarding;
static lv_obj_t *hub_onb_offline_btn;
static lv_obj_t *hub_onb_offline_lbl;

static lv_obj_t *hub_connected;
static lv_obj_t *hub_conn_dot;
static lv_obj_t *hub_conn_state_lbl;
static lv_obj_t *hub_url_lbl;
static lv_obj_t *hub_off_sub_lbl;
static lv_obj_t *hub_qual_lbl;
static lv_obj_t *hub_clear_row;
static lv_obj_t *hub_clear_sub_lbl;

// List widgets
static lv_obj_t *list_title_lbl;
static lv_obj_t *list_status_lbl;
static lv_obj_t *list_action_bar;
static lv_obj_t *list_scroll;

// Setup widgets (single visible field at a time -> NEVER collides with keyboard!)
static lv_obj_t *setup_url_field;
static lv_obj_t *setup_tok_field;
static lv_obj_t *setup_status_lbl;
static lv_obj_t *setup_tab_url;
static lv_obj_t *setup_tab_tok;
static lv_obj_t *setup_saved_btn;
static lv_obj_t *setup_saved_lbl;
static keyboard_t *setup_kb;
static bool setup_editing_token;

// Search widgets
static lv_obj_t *search_field;
static keyboard_t *search_kb;

// Displayed list state (UI thread only)
static ytm_track_t cur_tracks[YTM_MAX_TRACKS];
static int cur_track_count;
static ytm_playlist_t cur_playlists[YTM_MAX_PLAYLISTS];
static int cur_playlist_count;
static bool list_is_playlists;
static bool list_is_offline;

// Queue snapshot guarded by queue_lock
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static ytm_track_t queue_tracks[YTM_MAX_TRACKS];
static int queue_track_count;

// Endless Infinite Radio state (~1.5 KB ring buffer of recent IDs -> zero repeats!)
#define YTM_RADIO_SEEN_MAX 48
#define YTM_RADIO_EXTEND_BATCH 15
static bool radio_mode;
static bool radio_extending;
static bool radio_play_when_ready;
static char radio_seen[YTM_RADIO_SEEN_MAX][YTM_ID_MAX];
static int radio_seen_head;
static int radio_seen_count;

static void radio_seen_reset(void) {
	radio_seen_head = 0;
	radio_seen_count = 0;
}

static void radio_seen_add(const char *id) {
	if (!ytm_valid_id(id)) return;
	for (int i = 0; i < radio_seen_count; i++) {
		if (strcmp(radio_seen[i], id) == 0) return;
	}
	snprintf(radio_seen[radio_seen_head], YTM_ID_MAX, "%s", id);
	radio_seen_head = (radio_seen_head + 1) % YTM_RADIO_SEEN_MAX;
	if (radio_seen_count < YTM_RADIO_SEEN_MAX) radio_seen_count++;
}

static void radio_seen_csv(char *out, size_t size) {
	out[0] = '\0';
	size_t pos = 0;
	// Send up to 24 newest IDs (keeps query URL compact & fast over cellular).
	int start = (radio_seen_count > 24) ? (radio_seen_count - 24) : 0;
	for (int k = start; k < radio_seen_count; k++) {
		int idx = (radio_seen_head - radio_seen_count + k + YTM_RADIO_SEEN_MAX) % YTM_RADIO_SEEN_MAX;
		int w = snprintf(out + pos, size - pos, "%s%s", pos > 0 ? "," : "", radio_seen[idx]);
		if (w <= 0 || pos + (size_t)w >= size) break;
		pos += (size_t)w;
	}
}

// Background worker (single slot, heap handoff)
typedef enum {
	YTM_JOB_NONE = 0,
	YTM_JOB_HEALTH,
	YTM_JOB_HOME,
	YTM_JOB_PLAYLISTS,
	YTM_JOB_PLAYLIST_TRACKS,
	YTM_JOB_RADIO,
	YTM_JOB_SEARCH,
	YTM_JOB_PLAY,
	YTM_JOB_LIKE,
	YTM_JOB_SYNC,
} ytm_job_kind_t;

static pthread_mutex_t job_lock = PTHREAD_MUTEX_INITIALIZER;
static bool job_busy;
static unsigned int job_gen;
static ytm_job_kind_t job_kind;
static char job_arg[192];
static int job_index;
static bool job_bool_arg;
static ytm_track_t job_track_snap;
#define YTM_MAX_AUTO_SKIP 10
#define YTM_PREFETCH_MAX_TRIES 6
static bool job_is_prepare;
static int prepare_skip_streak;
static ytm_job_kind_t last_list_kind;
static char last_list_arg[192];
static int last_list_idx;

static bool job_ok;
static char job_err[160];
static char job_result_title[128];
static char job_play_path[512];
static ytm_health_t job_health;
static ytm_track_t *job_tracks_heap;
static int job_track_count;
static ytm_playlist_t *job_playlists_heap;
static int job_playlist_count;
static int job_sync_done;
static int job_sync_total;

static bool conn_verified;
static char conn_status_text[96];

static void refresh_hub(void);
static void render_tracks_list(const char *title, bool offline);
static void render_playlists_list(void);
static void render_empty_or_error(const char *msg, bool show_retry);
static bool start_job(ytm_job_kind_t kind, const char *arg, int idx, bool bflag, const ytm_track_t *snap);

static void decor_only(lv_obj_t *obj) { lv_obj_set_clickable(obj, false); }

static void format_dur(int secs, char *out, size_t size) {
	if (secs <= 0) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%d:%02d", secs / 60, secs % 60);
}

static void refresh_hub(void) {
	int cnt = 0;
	unsigned long long bytes = 0;
	ytmcache_stats(&cnt, &bytes);
	bool configured = ytm_configured();

	if (hub_onboarding) {
		lv_obj_set_hidden(hub_onboarding, configured);
	}
	if (hub_connected) {
		lv_obj_set_hidden(hub_connected, !configured);
	}

	if (!configured) {
		if (hub_onb_offline_btn && hub_onb_offline_lbl) {
			if (cnt > 0) {
				char buf[64];
				snprintf(buf, sizeof(buf), "Cached Offline (%d)", cnt);
				lv_label_set_text(hub_onb_offline_lbl, buf);
				lv_obj_set_hidden(hub_onb_offline_btn, false);
			} else {
				lv_obj_set_hidden(hub_onb_offline_btn, true);
			}
		}
		return;
	}

	if (hub_url_lbl) {
		lv_label_set_text(hub_url_lbl, ytm_get_bridge_url());
	}
	if (hub_conn_dot && hub_conn_state_lbl) {
		lv_color_t col = conn_verified ? YTM_GREEN : YTM_AMBER;
		lv_obj_set_style_bg_color(hub_conn_dot, col, 0);
		lv_label_set_text(hub_conn_state_lbl,
						  conn_status_text[0] ? conn_status_text : (conn_verified ? "Connected" : "Tap to test / edit"));
		lv_obj_set_style_text_color(hub_conn_state_lbl, col, 0);
	}
	if (hub_off_sub_lbl) {
		char buf[48];
		if (cnt == 0) {
			snprintf(buf, sizeof(buf), "Empty");
		} else {
			unsigned long long mb10 = (bytes * 10ULL) / (1024ULL * 1024ULL);
			snprintf(buf, sizeof(buf), "%d  •  %llu.%llu MB", cnt, mb10 / 10ULL, mb10 % 10ULL);
		}
		lv_label_set_text(hub_off_sub_lbl, buf);
	}
	if (hub_qual_lbl) {
		lv_label_set_text(hub_qual_lbl, ytm_get_quality() == YTM_QUALITY_OPUS ? "Opus 160" : "AAC 128");
	}
	if (hub_clear_row && hub_clear_sub_lbl) {
		if (cnt > 0) {
			unsigned long long mb10 = (bytes * 10ULL) / (1024ULL * 1024ULL);
			char buf[48];
			snprintf(buf, sizeof(buf), "Free %llu.%llu MB", mb10 / 10ULL, mb10 % 10ULL);
			lv_label_set_text(hub_clear_sub_lbl, buf);
			lv_obj_set_hidden(hub_clear_row, false);
		} else {
			lv_obj_set_hidden(hub_clear_row, true);
		}
	}
}

static void on_theme_refresh(void) {
	const theme_palette_t *p = theme();
	if (ytm_screen) lv_obj_set_style_bg_color(ytm_screen, p->screen_bg, 0);
	if (ytm_list_screen) lv_obj_set_style_bg_color(ytm_list_screen, p->screen_bg, 0);
	if (ytm_setup_screen) lv_obj_set_style_bg_color(ytm_setup_screen, p->screen_bg, 0);
	if (ytm_search_screen) lv_obj_set_style_bg_color(ytm_search_screen, p->screen_bg, 0);
	if (list_title_lbl) lv_obj_set_style_text_color(list_title_lbl, p->text_primary, 0);
}

// ---------------------------------------------------------------------------
// Single-slot coalesced next-track prefetch
// ---------------------------------------------------------------------------

static pthread_mutex_t prefetch_lock = PTHREAD_MUTEX_INITIALIZER;
static bool prefetch_active;
static unsigned int prefetch_gen;
static ytm_track_t prefetch_target;
static int prefetch_start_idx;
static int prefetch_quality;

static void *prefetch_thread(void *arg) {
	(void)arg;
	for (;;) {
		streamturn_wait_idle();
		pthread_mutex_lock(&prefetch_lock);
		unsigned int my_gen = prefetch_gen;
		ytm_track_t target = prefetch_target;
		int cur_idx = prefetch_start_idx;
		int q = prefetch_quality;
		pthread_mutex_unlock(&prefetch_lock);

		// Empty target.id means cancelled (user switched to SD card / another service).
		// Walk forward up to YTM_PREFETCH_MAX_TRIES tracks if a track fails to download
		// so buffering keeps going in the background while the current song plays.
		if (target.id[0] && ytmcache_ready() && ytm_configured() && ytm_valid_id(target.id)) {
			for (int attempt = 0; attempt < YTM_PREFETCH_MAX_TRIES; attempt++) {
				pthread_mutex_lock(&prefetch_lock);
				bool stale = (prefetch_gen != my_gen);
				pthread_mutex_unlock(&prefetch_lock);
				if (stale) {
					break;
				}
				char existing[512];
				if (ytmcache_has(target.id, ytm_expected_ext(q), existing, sizeof(existing))) {
					break;
				}
				if (ytmcache_download_full(&target, q)) {
					break;
				}
				// Advance to the next queued track and keep trying while playing.
				bool found_next = false;
				pthread_mutex_lock(&queue_lock);
				int next_i = cur_idx + 1;
				if (next_i >= 0 && next_i < queue_track_count) {
					target = queue_tracks[next_i];
					cur_idx = next_i;
					found_next = ytm_valid_id(target.id);
				}
				pthread_mutex_unlock(&queue_lock);
				if (!found_next) {
					break;
				}
			}
		}

		pthread_mutex_lock(&prefetch_lock);
		if (prefetch_gen == my_gen) {
			prefetch_active = false;
			pthread_mutex_unlock(&prefetch_lock);
			break;
		}
		pthread_mutex_unlock(&prefetch_lock);
	}
	ui_trim_heap();
	return NULL;
}

static void schedule_next_prefetch(int played_idx) {
	ytm_track_t next_t;
	int next_idx = played_idx + 1;
	bool found = false;
	pthread_mutex_lock(&queue_lock);
	if (next_idx >= 0 && next_idx < queue_track_count) {
		next_t = queue_tracks[next_idx];
		found = true;
	}
	pthread_mutex_unlock(&queue_lock);
	if (!found || !ytm_configured()) {
		return;
	}

	pthread_mutex_lock(&prefetch_lock);
	prefetch_gen++;
	prefetch_target = next_t;
	prefetch_start_idx = next_idx;
	prefetch_quality = ytm_get_quality();
	bool need_spawn = !prefetch_active;
	if (need_spawn) {
		prefetch_active = true;
	}
	pthread_mutex_unlock(&prefetch_lock);
	if (!need_spawn) {
		return;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, ytm_ui_stack_size());
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_t tid;
	int rc = pthread_create(&tid, &attr, prefetch_thread, NULL);
	pthread_attr_destroy(&attr);
	if (rc != 0) {
		pthread_mutex_lock(&prefetch_lock);
		prefetch_active = false;
		pthread_mutex_unlock(&prefetch_lock);
	}
}

// ---------------------------------------------------------------------------
// Queue playback helper
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Endless Radio Auto-Extend (runs silently in background near end of queue)
// ---------------------------------------------------------------------------

typedef struct {
	ytm_track_t items[YTM_RADIO_EXTEND_BATCH];
	int count;
} ytm_radio_batch_t;

static void radio_append_ui(void *arg) {
	ytm_radio_batch_t *b = (ytm_radio_batch_t *)arg;
	if (!b) return;
	int q = ytm_get_quality();
	const char *ext = ytm_expected_ext(q);
	int added = 0;

	int first_new_idx = -1;
	ytm_track_t first_new_track;
	bool auto_play_new = false;
	memset(&first_new_track, 0, sizeof(first_new_track));

	pthread_mutex_lock(&queue_lock);
	if (radio_mode) {
		for (int i = 0; i < b->count; i++) {
			// Ensure unique against seen ring buffer
			bool dup = false;
			for (int s = 0; s < radio_seen_count; s++) {
				if (strcmp(radio_seen[s], b->items[i].id) == 0) {
					dup = true;
					break;
				}
			}
			if (dup) continue;
			char pbuf[512];
			if (!ytmcache_find(b->items[i].id, pbuf, sizeof(pbuf))) {
				ytmcache_path(b->items[i].id, ext, pbuf, sizeof(pbuf));
			}
			if (playlist_insert_at(pbuf, playlist_count())) {
				radio_seen_add(b->items[i].id);
				// Rolling window keeps queue_tracks strictly <= YTM_MAX_TRACKS (zero RAM growth!).
				if (queue_track_count >= YTM_MAX_TRACKS) {
					memmove(&queue_tracks[0], &queue_tracks[1], (YTM_MAX_TRACKS - 1) * sizeof(ytm_track_t));
					queue_track_count = YTM_MAX_TRACKS - 1;
				}
				if (first_new_idx < 0) {
					first_new_idx = queue_track_count;
					first_new_track = b->items[i];
				}
				queue_tracks[queue_track_count++] = b->items[i];
				added++;
			}
		}
	}
	if (radio_play_when_ready && added > 0 && first_new_idx >= 0) {
		auto_play_new = true;
	}
	radio_play_when_ready = false;
	radio_extending = false;
	pthread_mutex_unlock(&queue_lock);

	if (added > 0) {
		device_state_queue_changed();
		if (auto_play_new) {
			pthread_mutex_lock(&job_lock);
			bool busy = job_busy;
			if (!busy) {
				job_is_prepare = true;
			}
			pthread_mutex_unlock(&job_lock);
			if (!busy && !start_job(YTM_JOB_PLAY, first_new_track.id, first_new_idx, false, &first_new_track)) {
				pthread_mutex_lock(&job_lock);
				job_is_prepare = false;
				pthread_mutex_unlock(&job_lock);
			}
		}
	}
	free(b);
	ui_trim_heap();
}

static void *radio_extend_thread(void *arg) {
	(void)arg;
	char seed[YTM_ID_MAX] = "";
	char excl[384] = "";
	pthread_mutex_lock(&queue_lock);
	if (queue_track_count > 0) {
		snprintf(seed, sizeof(seed), "%s", queue_tracks[queue_track_count - 1].id);
		radio_seen_csv(excl, sizeof(excl));
	}
	pthread_mutex_unlock(&queue_lock);

	if (!ytm_valid_id(seed) || !ytm_configured()) {
		pthread_mutex_lock(&queue_lock);
		radio_extending = false;
		radio_play_when_ready = false;
		pthread_mutex_unlock(&queue_lock);
		return NULL;
	}

	ytm_radio_batch_t *b = (ytm_radio_batch_t *)calloc(1, sizeof(*b));
	if (!b) {
		pthread_mutex_lock(&queue_lock);
		radio_extending = false;
		radio_play_when_ready = false;
		pthread_mutex_unlock(&queue_lock);
		return NULL;
	}

	int n = 0;
	bool ok = ytm_get_radio_filtered(seed, YTM_RADIO_EXTEND_BATCH, excl, b->items, YTM_RADIO_EXTEND_BATCH, &n);
	// If exclusion list drained the radio response, retry once without exclude
	// so Radio refreshes seamlessly instead of stopping at the end.
	if (!ok || n <= 0) {
		n = 0;
		ok = ytm_get_radio_filtered(seed, YTM_RADIO_EXTEND_BATCH, NULL, b->items, YTM_RADIO_EXTEND_BATCH, &n);
	}
	if (ok && n > 0) {
		b->count = n;
		gui_post(radio_append_ui, b);
	} else {
		free(b);
		pthread_mutex_lock(&queue_lock);
		radio_extending = false;
		radio_play_when_ready = false;
		pthread_mutex_unlock(&queue_lock);
	}
	ui_trim_heap();
	return NULL;
}

static void maybe_extend_radio(int current_idx) {
	pthread_mutex_lock(&queue_lock);
	bool should = radio_mode && !radio_extending && ytm_configured() &&
				  queue_track_count > 0 && current_idx >= queue_track_count - 5;
	if (should) {
		radio_extending = true;
	}
	pthread_mutex_unlock(&queue_lock);
	if (!should) return;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, ytm_ui_stack_size());
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_t tid;
	if (pthread_create(&tid, &attr, radio_extend_thread, NULL) != 0) {
		pthread_mutex_lock(&queue_lock);
		radio_extending = false;
		pthread_mutex_unlock(&queue_lock);
	}
	pthread_attr_destroy(&attr);
}

static void start_queue_playback(int idx, const char *ready_path) {
	pthread_mutex_lock(&queue_lock);
	queue_track_count = cur_track_count;
	memcpy(queue_tracks, cur_tracks, (size_t)queue_track_count * sizeof(ytm_track_t));
	int count = queue_track_count;
	if (radio_mode) {
		for (int i = 0; i < count; i++) {
			radio_seen_add(queue_tracks[i].id);
		}
	}
	pthread_mutex_unlock(&queue_lock);

	if (count <= 0 || idx < 0 || idx >= count) {
		return;
	}

	char (*qbufs)[512] = (char (*)[512])calloc((size_t)count, sizeof(*qbufs));
	const char **qptrs = (const char **)calloc((size_t)count, sizeof(const char *));
	if (!qbufs || !qptrs) {
		free(qbufs);
		free(qptrs);
		toast_error("Out of memory");
		return;
	}

	int q = ytm_get_quality();
	const char *ext = ytm_expected_ext(q);
	for (int i = 0; i < count; i++) {
		if (i == idx) {
			snprintf(qbufs[i], 512, "%s", ready_path);
		} else if (!ytmcache_find(cur_tracks[i].id, qbufs[i], 512)) {
			ytmcache_path(cur_tracks[i].id, ext, qbufs[i], 512);
		}
		qptrs[i] = qbufs[i];
	}

	device_state_play_list(qptrs, count, idx);
	player_refresh_now_playing();
	switch_screen(player_screen);
	free(qptrs);
	free(qbufs);

	if (!list_is_offline) {
		schedule_next_prefetch(idx);
		maybe_extend_radio(idx);
	}
}

// ---------------------------------------------------------------------------
// Row callbacks
// ---------------------------------------------------------------------------

static void retry_last_cb(lv_event_t *e) {
	(void)e;
	if (last_list_kind == YTM_JOB_NONE) {
		switch_screen(ytm_setup_screen);
		return;
	}
	toast_busy("Retrying...");
	start_job(last_list_kind, last_list_arg, last_list_idx, false, NULL);
}

static void playlist_row_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) return;
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx < 0 || idx >= cur_playlist_count) return;
	toast_busy("Loading...");
	start_job(YTM_JOB_PLAYLIST_TRACKS, cur_playlists[idx].id, idx, false, NULL);
}

static void track_play_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) return;
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx < 0 || idx >= cur_track_count) return;
	char cached[512];
	if (ytmcache_find(cur_tracks[idx].id, cached, sizeof(cached))) {
		start_queue_playback(idx, cached);
		return;
	}
	if (list_is_offline) {
		toast_error("File missing from cache");
		return;
	}
	pthread_mutex_lock(&job_lock);
	bool busy = job_busy;
	pthread_mutex_unlock(&job_lock);
	if (busy) {
		toast_plain("Busy, please wait");
		return;
	}
	// Show spinner BEFORE spawning worker_thread so a fast failure can never
	// race past toast_busy_end() and leave "Buffering..." stuck on screen.
	prepare_skip_streak = 0;
	toast_busy_dismissable("Buffering...");
	if (!start_job(YTM_JOB_PLAY, cur_tracks[idx].id, idx, false, &cur_tracks[idx])) {
		toast_busy_end();
	}
}

static void play_all_cb(lv_event_t *e) {
	(void)e;
	if (cur_track_count <= 0) return;
	char cached[512];
	if (ytmcache_find(cur_tracks[0].id, cached, sizeof(cached))) {
		start_queue_playback(0, cached);
		return;
	}
	pthread_mutex_lock(&job_lock);
	bool busy = job_busy;
	pthread_mutex_unlock(&job_lock);
	if (busy) {
		toast_plain("Busy, please wait");
		return;
	}
	toast_busy_dismissable("Buffering...");
	if (!start_job(YTM_JOB_PLAY, cur_tracks[0].id, 0, false, &cur_tracks[0])) {
		toast_busy_end();
	}
}

static void shuffle_play_cb(lv_event_t *e) {
	(void)e;
	if (cur_track_count <= 1) {
		play_all_cb(e);
		return;
	}
	for (int i = cur_track_count - 1; i > 0; i--) {
		int j = rand() % (i + 1);
		ytm_track_t tmp = cur_tracks[i];
		cur_tracks[i] = cur_tracks[j];
		cur_tracks[j] = tmp;
	}
	render_tracks_list(lv_label_get_text(list_title_lbl), list_is_offline);
	play_all_cb(e);
}

static void track_radio_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) return;
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx < 0 || idx >= cur_track_count) return;
	if (!ytm_configured()) {
		toast_error("Configure bridge for Radio");
		return;
	}
	toast_busy("Starting radio...");
	start_job(YTM_JOB_RADIO, cur_tracks[idx].id, idx, false, &cur_tracks[idx]);
}

static void track_like_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) return;
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx < 0 || idx >= cur_track_count) return;
	start_job(YTM_JOB_LIKE, cur_tracks[idx].id, idx, !cur_tracks[idx].liked, &cur_tracks[idx]);
}

// ---------------------------------------------------------------------------
// List renderers (pure flexbox -> zero overlaps mathematically!)
// ---------------------------------------------------------------------------

static void render_empty_or_error(const char *msg, bool show_retry) {
	lv_obj_clean(list_scroll);
	if (list_action_bar) lv_obj_set_hidden(list_action_bar, true);
	if (list_status_lbl) lv_label_set_text(list_status_lbl, "");

	lv_obj_t *box = lv_obj_create(list_scroll);
	lv_obj_remove_style_all(box);
	lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_color(box, theme()->surface, 0);
	lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(box, 16, 0);
	lv_obj_set_style_pad_all(box, 24, 0);
	lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(box, 16, 0);

	lv_obj_t *lbl = lv_label_create(box);
	lv_label_set_text(lbl, msg ? msg : "Nothing here yet.");
	lv_obj_set_style_text_font(lbl, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(lbl, theme()->text_primary, 0);
	lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(lbl, lv_pct(100));
	lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);

	if (show_retry) {
		lv_obj_t *btn = lv_obj_create(box);
		lv_obj_remove_style_all(btn);
		lv_obj_set_size(btn, 168, 46);
		lv_obj_set_style_radius(btn, 23, 0);
		lv_obj_set_style_bg_color(btn, YTM_RED, 0);
		lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
		lv_obj_set_clickable(btn, true);
		lv_obj_add_event_cb(btn, retry_last_cb, LV_EVENT_CLICKED, NULL);

		lv_obj_t *bt = lv_label_create(btn);
		lv_label_set_text(bt, "Retry");
		lv_obj_set_style_text_font(bt, &font_ui_20_bold, 0);
		lv_obj_set_style_text_color(bt, lv_color_white(), 0);
		lv_obj_center(bt);
		decor_only(bt);
	}
}

static void render_playlists_list(void) {
	list_is_playlists = true;
	list_is_offline = false;
	lv_label_set_text(list_title_lbl, "Playlists");
	if (list_action_bar) lv_obj_set_hidden(list_action_bar, true);

	if (cur_playlist_count == 0) {
		render_empty_or_error("No playlists found.\nCheck browser.json on bridge.", true);
		return;
	}
	lv_obj_clean(list_scroll);
	char st[48];
	snprintf(st, sizeof(st), "%d playlists", cur_playlist_count);
	lv_label_set_text(list_status_lbl, st);

	for (int i = 0; i < cur_playlist_count; i++) {
		lv_obj_t *row = lv_obj_create(list_scroll);
		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
		lv_obj_set_style_bg_color(row, theme()->surface, 0);
		lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(row, 14, 0);
		lv_obj_set_style_pad_hor(row, 16, 0);
		lv_obj_set_style_pad_ver(row, 14, 0);
		lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(row, 4, 0);
		lv_obj_set_clickable(row, true);
		lv_obj_add_event_cb(row, playlist_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lv_obj_t *t = lv_label_create(row);
		lv_label_set_text(t, cur_playlists[i].title);
		lv_obj_set_style_text_font(t, &font_ui_20_bold, 0);
		lv_obj_set_style_text_color(t, theme()->text_primary, 0);
		lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
		lv_obj_set_width(t, lv_pct(100));
		decor_only(t);

		char sub[160];
		if (cur_playlists[i].count > 0) {
			snprintf(sub, sizeof(sub), "%d tracks  •  %.90s", cur_playlists[i].count,
					 cur_playlists[i].subtitle[0] ? cur_playlists[i].subtitle : "YouTube Music");
		} else {
			snprintf(sub, sizeof(sub), "%s",
					 cur_playlists[i].subtitle[0] ? cur_playlists[i].subtitle : "YouTube Music");
		}
		lv_obj_t *s = lv_label_create(row);
		lv_label_set_text(s, sub);
		lv_obj_set_style_text_font(s, &font_ui_16, 0);
		lv_obj_set_style_text_color(s, YTM_MUTED, 0);
		lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
		lv_obj_set_width(s, lv_pct(100));
		decor_only(s);
	}
}

static void render_tracks_list(const char *title, bool offline) {
	list_is_playlists = false;
	list_is_offline = offline;
	lv_label_set_text(list_title_lbl, title && title[0] ? title : "YT Music");

	if (cur_track_count == 0) {
		render_empty_or_error(offline ? "No tracks cached offline.\nRun Sync Daily Mix first." : "No tracks found.",
							  !offline);
		return;
	}
	if (list_action_bar) lv_obj_set_hidden(list_action_bar, false);

	lv_obj_clean(list_scroll);
	char st_buf[64];
	if (offline) {
		snprintf(st_buf, sizeof(st_buf), "%d cached (Wi-Fi free)", cur_track_count);
	} else if (radio_mode) {
		snprintf(st_buf, sizeof(st_buf), "Endless Radio • %d queued (auto-extends)", cur_track_count);
	} else {
		snprintf(st_buf, sizeof(st_buf), "%d tracks", cur_track_count);
	}
	lv_label_set_text(list_status_lbl, st_buf);

	for (int i = 0; i < cur_track_count; i++) {
		ytm_track_t *tr = &cur_tracks[i];
		char dummy[512];
		bool cached = ytmcache_find(tr->id, dummy, sizeof(dummy));

		// Pure flex ROW: [left text column (flex_grow=1)] [right action buttons]
		lv_obj_t *row = lv_obj_create(list_scroll);
		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
		lv_obj_set_style_bg_color(row, theme()->surface, 0);
		lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(row, 14, 0);
		lv_obj_set_style_pad_hor(row, 14, 0);
		lv_obj_set_style_pad_ver(row, 12, 0);
		lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_style_pad_column(row, 10, 0);
		lv_obj_set_clickable(row, true);
		lv_obj_add_event_cb(row, track_play_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lv_obj_t *txt_col = lv_obj_create(row);
		lv_obj_remove_style_all(txt_col);
		lv_obj_set_height(txt_col, LV_SIZE_CONTENT);
		lv_obj_set_flex_grow(txt_col, 1);
		lv_obj_set_flex_flow(txt_col, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(txt_col, 4, 0);
		decor_only(txt_col);

		lv_obj_t *tlbl = lv_label_create(txt_col);
		lv_label_set_text(tlbl, tr->title);
		lv_obj_set_style_text_font(tlbl, &font_ui_20_bold, 0);
		lv_obj_set_style_text_color(tlbl, theme()->text_primary, 0);
		lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
		lv_obj_set_width(tlbl, lv_pct(100));
		decor_only(tlbl);

		char dur[16];
		format_dur(tr->duration, dur, sizeof(dur));
		char sub[192];
		if (cached && dur[0]) {
			snprintf(sub, sizeof(sub), "[SD] %.70s • %s", tr->artist[0] ? tr->artist : "YT Music", dur);
		} else if (cached) {
			snprintf(sub, sizeof(sub), "[SD] %.70s", tr->artist[0] ? tr->artist : "Offline");
		} else if (dur[0]) {
			snprintf(sub, sizeof(sub), "%.70s • %s", tr->artist[0] ? tr->artist : "YT Music", dur);
		} else {
			snprintf(sub, sizeof(sub), "%.70s", tr->artist[0] ? tr->artist : "YT Music");
		}
		lv_obj_t *slbl = lv_label_create(txt_col);
		lv_label_set_text(slbl, sub);
		lv_obj_set_style_text_font(slbl, &font_ui_16, 0);
		lv_obj_set_style_text_color(slbl, cached ? YTM_GREEN : YTM_MUTED, 0);
		lv_label_set_long_mode(slbl, LV_LABEL_LONG_DOT);
		lv_obj_set_width(slbl, lv_pct(100));
		decor_only(slbl);

		lv_obj_t *btn_row = lv_obj_create(row);
		lv_obj_remove_style_all(btn_row);
		lv_obj_set_size(btn_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
		lv_obj_set_style_pad_column(btn_row, 8, 0);
		decor_only(btn_row);

		lv_obj_t *rbtn = lv_obj_create(btn_row);
		lv_obj_remove_style_all(rbtn);
		lv_obj_set_size(rbtn, 42, 42);
		lv_obj_set_style_radius(rbtn, 12, 0);
		lv_obj_set_style_bg_color(rbtn, YTM_BTN_DARK, 0);
		lv_obj_set_style_bg_opa(rbtn, LV_OPA_COVER, 0);
		lv_obj_set_clickable(rbtn, true);
		lv_obj_add_event_cb(rbtn, track_radio_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lv_obj_t *rl = lv_label_create(rbtn);
		lv_label_set_text(rl, "R");
		lv_obj_set_style_text_font(rl, &font_ui_20_bold, 0);
		lv_obj_set_style_text_color(rl, lv_color_white(), 0);
		lv_obj_center(rl);
		decor_only(rl);

		if (!offline) {
			lv_obj_t *lbtn = lv_obj_create(btn_row);
			lv_obj_remove_style_all(lbtn);
			lv_obj_set_size(lbtn, 42, 42);
			lv_obj_set_style_radius(lbtn, 12, 0);
			lv_obj_set_style_bg_color(lbtn, tr->liked ? YTM_RED : YTM_BTN_DARK, 0);
			lv_obj_set_style_bg_opa(lbtn, LV_OPA_COVER, 0);
			lv_obj_set_clickable(lbtn, true);
			lv_obj_add_event_cb(lbtn, track_like_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

			lv_obj_t *ll = lv_label_create(lbtn);
			lv_label_set_text(ll, tr->liked ? "*" : "+");
			lv_obj_set_style_text_font(ll, &font_ui_22_bold, 0);
			lv_obj_set_style_text_color(ll, lv_color_white(), 0);
			lv_obj_center(ll);
			decor_only(ll);
		}
	}
}

// ---------------------------------------------------------------------------
// Worker completion (UI thread)
// ---------------------------------------------------------------------------

static void job_done_ui(void *arg) {
	(void)arg;
	pthread_mutex_lock(&job_lock);
	ytm_job_kind_t kind = job_kind;
	bool ok = job_ok;
	char err[160];
	snprintf(err, sizeof(err), "%s", job_err);
	char title[128];
	snprintf(title, sizeof(title), "%s", job_result_title);
	int idx = job_index;
	bool bflag = job_bool_arg;
	ytm_health_t h = job_health;
	char play_path[512];
	snprintf(play_path, sizeof(play_path), "%s", job_play_path);
	int sync_done = job_sync_done;
	int sync_total = job_sync_total;
	ytm_track_t *theap = job_tracks_heap;
	int tcount = job_track_count;
	ytm_playlist_t *pheap = job_playlists_heap;
	int pcount = job_playlist_count;

	job_tracks_heap = NULL;
	job_playlists_heap = NULL;
	job_track_count = 0;
	job_playlist_count = 0;
	job_busy = false;
	job_kind = YTM_JOB_NONE;
	pthread_mutex_unlock(&job_lock);

	toast_busy_end();

	if (kind == YTM_JOB_HEALTH) {
		if (ok) {
			conn_verified = true;
			// Persist as Saved IP preset for 1-tap auto-connect next time!
			ytm_set_saved_url(ytm_get_bridge_url());
			snprintf(conn_status_text, sizeof(conn_status_text), "Online • auth:%s • ffmpeg:%s",
					 h.auth ? "yes" : "no", h.ffmpeg ? "yes" : "no");
			if (setup_status_lbl) {
				lv_label_set_text(setup_status_lbl, conn_status_text);
				lv_obj_set_style_text_color(setup_status_lbl, YTM_GREEN, 0);
			}
			toast_success("Bridge connected");
			if (lv_screen_active() == ytm_setup_screen) {
				switch_screen_no_history(ytm_screen);
			}
		} else {
			conn_verified = false;
			snprintf(conn_status_text, sizeof(conn_status_text), "%.90s", err[0] ? err : "Unreachable");
			if (setup_status_lbl) {
				lv_label_set_text(setup_status_lbl, conn_status_text);
				lv_obj_set_style_text_color(setup_status_lbl, YTM_RED, 0);
			}
			toast_error(conn_status_text);
		}
		refresh_hub();
		free(theap);
		free(pheap);
		ui_trim_heap();
		return;
	}

	if (kind == YTM_JOB_PLAY) {
		bool from_prep = job_is_prepare;
		job_is_prepare = false;
		free(theap);
		free(pheap);
		if (!ok || !play_path[0]) {
			bool is_radio = false;
			bool has_next = false;
			int next_idx = idx + 1;
			ytm_track_t next_snap;
			memset(&next_snap, 0, sizeof(next_snap));

			pthread_mutex_lock(&queue_lock);
			is_radio = radio_mode;
			if (from_prep) {
				if (next_idx >= 0 && next_idx < queue_track_count) {
					next_snap = queue_tracks[next_idx];
					has_next = true;
				}
			} else if (!list_is_offline) {
				if (next_idx >= 0 && next_idx < cur_track_count) {
					next_snap = cur_tracks[next_idx];
					has_next = true;
				}
			}
			pthread_mutex_unlock(&queue_lock);

			if (!list_is_offline && prepare_skip_streak < YTM_MAX_AUTO_SKIP) {
				if (has_next) {
					prepare_skip_streak++;
					toast_plain("Track unavailable, skipping...");
					pthread_mutex_lock(&job_lock);
					job_is_prepare = from_prep;
					pthread_mutex_unlock(&job_lock);
					if (!start_job(YTM_JOB_PLAY, next_snap.id, next_idx, false, &next_snap)) {
						pthread_mutex_lock(&job_lock);
						job_is_prepare = false;
						pthread_mutex_unlock(&job_lock);
						toast_error(err[0] ? err : "Playback failed");
					}
					ui_trim_heap();
					return;
				}
				if (is_radio) {
					// Reached the end of the radio queue while skipping failed tracks -> refresh radio!
					pthread_mutex_lock(&queue_lock);
					radio_play_when_ready = true;
					pthread_mutex_unlock(&queue_lock);
					toast_plain("Refreshing radio...");
					maybe_extend_radio(idx);
					ui_trim_heap();
					return;
				}
			}
			prepare_skip_streak = 0;
			toast_error(err[0] ? err : "Playback failed");
			ui_trim_heap();
			return;
		}
		prepare_skip_streak = 0;
		if (from_prep) {
			device_state_play_queue_index(idx);
			player_refresh_now_playing();
			switch_screen(player_screen);
			schedule_next_prefetch(idx);
			maybe_extend_radio(idx);
		} else {
			start_queue_playback(idx, play_path);
		}
		refresh_hub();
		ui_trim_heap();
		return;
	}

	if (kind == YTM_JOB_LIKE) {
		free(theap);
		free(pheap);
		if (ok && idx >= 0 && idx < cur_track_count) {
			cur_tracks[idx].liked = bflag;
			toast_success(bflag ? "Liked" : "Unliked");
			if (!list_is_playlists) render_tracks_list(lv_label_get_text(list_title_lbl), list_is_offline);
		} else {
			toast_error(err[0] ? err : "Like failed");
		}
		return;
	}

	if (kind == YTM_JOB_SYNC) {
		free(theap);
		free(pheap);
		char msg[96];
		if (ok) {
			snprintf(msg, sizeof(msg), "Synced %d/%d offline", sync_done, sync_total);
			toast_success(msg);
		} else {
			snprintf(msg, sizeof(msg), "Sync %d/%d: %.48s", sync_done, sync_total, err);
			toast_error(msg);
		}
		refresh_hub();
		return;
	}

	if (!ok) {
		free(theap);
		free(pheap);
		ui_trim_heap();
		render_empty_or_error(err[0] ? err : "Request failed", true);
		switch_screen(ytm_list_screen);
		toast_error(err[0] ? err : "Request failed");
		return;
	}

	if (kind == YTM_JOB_PLAYLISTS) {
		if (pheap) {
			cur_playlist_count = pcount;
			memcpy(cur_playlists, pheap, (size_t)pcount * sizeof(ytm_playlist_t));
		}
		render_playlists_list();
		switch_screen(ytm_list_screen);
	} else {
		if (theap) {
			cur_track_count = tcount;
			memcpy(cur_tracks, theap, (size_t)tcount * sizeof(ytm_track_t));
		}
		pthread_mutex_lock(&queue_lock);
		if (kind == YTM_JOB_RADIO) {
			radio_mode = true;
			radio_extending = false;
			radio_seen_reset();
			for (int i = 0; i < cur_track_count; i++) {
				radio_seen_add(cur_tracks[i].id);
			}
		} else {
			radio_mode = false;
		}
		pthread_mutex_unlock(&queue_lock);
		render_tracks_list(title, false);
		switch_screen(ytm_list_screen);
	}
	free(theap);
	free(pheap);
	ui_trim_heap();
}

// ---------------------------------------------------------------------------
// Background worker thread
// ---------------------------------------------------------------------------

static void *worker_thread(void *arg) {
	(void)arg;
	pthread_mutex_lock(&job_lock);
	ytm_job_kind_t kind = job_kind;
	char arg_str[192];
	snprintf(arg_str, sizeof(arg_str), "%s", job_arg);
	int idx = job_index;
	bool bflag = job_bool_arg;
	ytm_track_t snap = job_track_snap;
	pthread_mutex_unlock(&job_lock);

	bool ok = false;
	char err[160] = "";
	char title[128] = "";
	char play_path[512] = "";
	ytm_health_t h;
	memset(&h, 0, sizeof(h));
	ytm_track_t *theap = NULL;
	ytm_playlist_t *pheap = NULL;
	int tcount = 0;
	int pcount = 0;
	bool more = false;
	int sync_done = 0;
	int sync_total = 0;

	switch (kind) {
		case YTM_JOB_HEALTH:
			ok = ytm_check_health(&h);
			if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			break;
		case YTM_JOB_HOME:
			snprintf(title, sizeof(title), "Quick Picks");
			theap = (ytm_track_t *)calloc(YTM_MAX_TRACKS, sizeof(ytm_track_t));
			if (theap) {
				ok = ytm_get_home(theap, YTM_MAX_TRACKS, &tcount);
				if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			} else {
				snprintf(err, sizeof(err), "Out of memory");
			}
			break;
		case YTM_JOB_PLAYLISTS:
			pheap = (ytm_playlist_t *)calloc(YTM_MAX_PLAYLISTS, sizeof(ytm_playlist_t));
			if (pheap) {
				ok = ytm_get_playlists(pheap, YTM_MAX_PLAYLISTS, &pcount);
				if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			} else {
				snprintf(err, sizeof(err), "Out of memory");
			}
			break;
		case YTM_JOB_PLAYLIST_TRACKS:
			snprintf(title, sizeof(title), "Playlist");
			theap = (ytm_track_t *)calloc(YTM_MAX_TRACKS, sizeof(ytm_track_t));
			if (theap) {
				ok = ytm_get_playlist_tracks(arg_str, 0, YTM_MAX_TRACKS, theap, YTM_MAX_TRACKS, &tcount, &more);
				if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			} else {
				snprintf(err, sizeof(err), "Out of memory");
			}
			break;
		case YTM_JOB_RADIO:
			snprintf(title, sizeof(title), "Up Next Radio");
			theap = (ytm_track_t *)calloc(YTM_MAX_TRACKS, sizeof(ytm_track_t));
			if (theap) {
				ok = ytm_get_radio(arg_str, YTM_MAX_TRACKS, theap, YTM_MAX_TRACKS, &tcount);
				if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			} else {
				snprintf(err, sizeof(err), "Out of memory");
			}
			break;
		case YTM_JOB_SEARCH:
			snprintf(title, sizeof(title), "Search: %.110s", arg_str);
			theap = (ytm_track_t *)calloc(YTM_MAX_TRACKS, sizeof(ytm_track_t));
			if (theap) {
				ok = ytm_search_songs(arg_str, YTM_MAX_TRACKS, theap, YTM_MAX_TRACKS, &tcount);
				if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			} else {
				snprintf(err, sizeof(err), "Out of memory");
			}
			break;
		case YTM_JOB_PLAY:
			ok = ytmcache_start(&snap, ytm_get_quality(), play_path, sizeof(play_path));
			if (!ok) snprintf(err, sizeof(err), "%s", ytmcache_last_error());
			break;
		case YTM_JOB_LIKE:
			ok = ytm_set_like(arg_str, bflag);
			if (!ok) snprintf(err, sizeof(err), "%s", ytm_last_error());
			break;
		case YTM_JOB_SYNC: {
			ytm_track_t *sync_list = (ytm_track_t *)calloc(20, sizeof(ytm_track_t));
			if (!sync_list) {
				ok = false;
				snprintf(err, sizeof(err), "Out of memory");
				break;
			}
			int sc = 0;
			if (!ytm_get_home(sync_list, 20, &sc)) {
				ok = false;
				snprintf(err, sizeof(err), "%s", ytm_last_error());
				free(sync_list);
				break;
			}
			sync_total = sc;
			ok = true;
			for (int i = 0; i < sc; i++) {
				if (!ytmcache_download_full(&sync_list[i], ytm_get_quality())) {
					ok = false;
					snprintf(err, sizeof(err), "%s", ytmcache_last_error());
					break;
				}
				sync_done++;
			}
			free(sync_list);
			break;
		}
		default:
			break;
	}

	pthread_mutex_lock(&job_lock);
	job_ok = ok;
	snprintf(job_err, sizeof(job_err), "%s", err);
	snprintf(job_result_title, sizeof(job_result_title), "%s", title);
	snprintf(job_play_path, sizeof(job_play_path), "%s", play_path);
	job_health = h;
	job_tracks_heap = theap;
	job_track_count = tcount;
	job_playlists_heap = pheap;
	job_playlist_count = pcount;
	job_sync_done = sync_done;
	job_sync_total = sync_total;
	job_index = idx;
	pthread_mutex_unlock(&job_lock);

	gui_post(job_done_ui, NULL);
	return NULL;
}

static bool start_job(ytm_job_kind_t kind, const char *arg, int idx, bool bflag, const ytm_track_t *snap) {
	pthread_mutex_lock(&job_lock);
	if (job_busy) {
		pthread_mutex_unlock(&job_lock);
		toast_plain("Busy, please wait");
		return false;
	}
	job_busy = true;
	job_gen++;
	job_kind = kind;
	snprintf(job_arg, sizeof(job_arg), "%s", arg ? arg : "");
	job_index = idx;
	job_bool_arg = bflag;
	if (snap) job_track_snap = *snap;
	else memset(&job_track_snap, 0, sizeof(job_track_snap));
	if (kind == YTM_JOB_HOME || kind == YTM_JOB_PLAYLISTS || kind == YTM_JOB_PLAYLIST_TRACKS || kind == YTM_JOB_RADIO ||
		kind == YTM_JOB_SEARCH) {
		last_list_kind = kind;
		snprintf(last_list_arg, sizeof(last_list_arg), "%s", arg ? arg : "");
		last_list_idx = idx;
	}
	pthread_mutex_unlock(&job_lock);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, ytm_ui_stack_size());
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_t tid;
	int rc = pthread_create(&tid, &attr, worker_thread, NULL);
	pthread_attr_destroy(&attr);
	if (rc != 0) {
		pthread_mutex_lock(&job_lock);
		job_busy = false;
		job_kind = YTM_JOB_NONE;
		pthread_mutex_unlock(&job_lock);
		return false;
	}
	return true;
}

static void cancel_ytm_background(void) {
	pthread_mutex_lock(&prefetch_lock);
	prefetch_gen++;
	memset(&prefetch_target, 0, sizeof(prefetch_target));
	pthread_mutex_unlock(&prefetch_lock);
	pthread_mutex_lock(&queue_lock);
	radio_mode = false;
	radio_play_when_ready = false;
	pthread_mutex_unlock(&queue_lock);
	ytmcache_abandon_all();
}

static void show_buffering_ui(void *arg) {
	unsigned int want_gen = (unsigned int)(uintptr_t)arg;
	pthread_mutex_lock(&job_lock);
	bool still_running = job_busy && job_gen == want_gen;
	pthread_mutex_unlock(&job_lock);
	if (still_running) {
		toast_busy_dismissable("Buffering...");
	}
}

bool ytmpage_prepare_track(const char *path) {
	// CRITICAL contract (device_state.h): MUST return true for files not owned
	// by ytmcache so SD card, Plex, Tidal, Qobuz, Jellyfin & Podcasts play normally!
	if (!ytmcache_owns(path)) {
		cancel_ytm_background();
		return true;
	}
	// Already streaming (growfile) or non-empty cached file on SD -> play right away!
	if (growfile_is_growing(path)) {
		return true;
	}
	struct stat st;
	if (stat(path, &st) == 0 && st.st_size > 0) {
		char c_vid[YTM_ID_MAX];
		if (ytmcache_id_from_path(path, c_vid, sizeof(c_vid))) {
			int c_idx = -1;
			pthread_mutex_lock(&queue_lock);
			for (int i = 0; i < queue_track_count; i++) {
				if (strcmp(queue_tracks[i].id, c_vid) == 0) {
					c_idx = i;
					break;
				}
			}
			pthread_mutex_unlock(&queue_lock);
			if (c_idx >= 0) {
				schedule_next_prefetch(c_idx);
				maybe_extend_radio(c_idx);
			}
		}
		return true;
	}

	char vid[YTM_ID_MAX];
	if (!ytmcache_id_from_path(path, vid, sizeof(vid))) {
		return false;
	}
	char ready[512];
	if (ytmcache_find(vid, ready, sizeof(ready))) {
		return true;
	}

	ytm_track_t snap;
	bool found = false;
	int found_idx = -1;
	pthread_mutex_lock(&queue_lock);
	for (int i = 0; i < queue_track_count; i++) {
		if (strcmp(queue_tracks[i].id, vid) == 0) {
			snap = queue_tracks[i];
			found = true;
			found_idx = i;
			break;
		}
	}
	pthread_mutex_unlock(&queue_lock);
	if (found_idx >= 0) {
		maybe_extend_radio(found_idx);
	}
	if (!found) {
		return false;
	}
	// Non-blocking: fetch on worker thread so the GUI never freezes!
	// Post the LVGL spinner with job_gen so a fast worker completion can never
	// leave "Buffering..." stuck on screen.
	pthread_mutex_lock(&job_lock);
	bool busy = job_busy;
	if (!busy) {
		job_is_prepare = true;
	}
	pthread_mutex_unlock(&job_lock);
	if (busy) {
		return false;
	}
	if (start_job(YTM_JOB_PLAY, snap.id, found_idx, false, &snap)) {
		pthread_mutex_lock(&job_lock);
		unsigned int g = job_gen;
		pthread_mutex_unlock(&job_lock);
		gui_post(show_buffering_ui, (void *)(uintptr_t)g);
	} else {
		pthread_mutex_lock(&job_lock);
		job_is_prepare = false;
		pthread_mutex_unlock(&job_lock);
	}
	return false;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

static void open_home_cb(lv_event_t *e) {
	(void)e;
	toast_busy("Loading picks...");
	start_job(YTM_JOB_HOME, "", 0, false, NULL);
}

static void open_playlists_cb(lv_event_t *e) {
	(void)e;
	toast_busy("Loading playlists...");
	start_job(YTM_JOB_PLAYLISTS, "", 0, false, NULL);
}

static void open_offline_cb(lv_event_t *e) {
	(void)e;
	pthread_mutex_lock(&queue_lock);
	radio_mode = false;
	radio_play_when_ready = false;
	pthread_mutex_unlock(&queue_lock);
	cur_track_count = ytmcache_list_offline(cur_tracks, YTM_MAX_TRACKS);
	render_tracks_list("Offline Cache", true);
	switch_screen(ytm_list_screen);
}

static void open_search_cb(lv_event_t *e) {
	(void)e;
	switch_screen(ytm_search_screen);
}

static void sync_offline_cb(lv_event_t *e) {
	(void)e;
	toast_busy("Syncing 20 picks...");
	start_job(YTM_JOB_SYNC, "", 0, false, NULL);
}

static void toggle_quality_cb(lv_event_t *e) {
	(void)e;
	int next = (ytm_get_quality() == YTM_QUALITY_M4A) ? YTM_QUALITY_OPUS : YTM_QUALITY_M4A;
	ytm_set_quality(next);
	refresh_hub();
	toast_plain(ytm_quality_label(next));
}

static void clear_cache_cb(lv_event_t *e) {
	(void)e;
	ytmcache_clear();
	refresh_hub();
	toast_success("Cache cleared");
}

static void update_setup_tabs(void) {
	lv_obj_set_style_bg_color(setup_tab_url, !setup_editing_token ? YTM_RED : YTM_BTN_DARK, 0);
	lv_obj_set_style_bg_color(setup_tab_tok, setup_editing_token ? YTM_RED : YTM_BTN_DARK, 0);
	lv_obj_set_hidden(setup_url_field, setup_editing_token);
	lv_obj_set_hidden(setup_tok_field, !setup_editing_token);
	keyboard_set_field(setup_kb, setup_editing_token ? setup_tok_field : setup_url_field);
	keyboard_show_caret(setup_url_field, !setup_editing_token);
	keyboard_show_caret(setup_tok_field, setup_editing_token);
}

static void select_url_tab_cb(lv_event_t *e) {
	(void)e;
	setup_editing_token = false;
	update_setup_tabs();
}

static void select_tok_tab_cb(lv_event_t *e) {
	(void)e;
	setup_editing_token = true;
	update_setup_tabs();
}

static void refresh_saved_chip(void) {
	if (!setup_saved_btn || !setup_saved_lbl) return;
	const char *saved = ytm_get_saved_url();
	if (saved && saved[0]) {
		char short_host[96];
		ytm_format_short_host(saved, short_host, sizeof(short_host));
		char buf[120];
		snprintf(buf, sizeof(buf), "Connect %.88s", short_host[0] ? short_host : saved);
		lv_label_set_text(setup_saved_lbl, buf);
		lv_obj_set_hidden(setup_saved_btn, false);
	} else {
		lv_obj_set_hidden(setup_saved_btn, true);
	}
}

static void connect_saved_cb(lv_event_t *e) {
	(void)e;
	const char *saved = ytm_get_saved_url();
	if (!saved || !saved[0]) return;
	ytm_set_bridge_url(saved);
	char short_host[96];
	ytm_format_short_host(saved, short_host, sizeof(short_host));
	if (setup_url_field) lv_textarea_set_text(setup_url_field, short_host);
	toast_busy("Connecting...");
	start_job(YTM_JOB_HEALTH, "", 0, false, NULL);
}

static void connect_hotspot_cb(lv_event_t *e) {
	(void)e;
	ytm_set_bridge_url("192.168.43.1");
	if (setup_url_field) lv_textarea_set_text(setup_url_field, "192.168.43.1");
	toast_busy("Connecting hotspot...");
	start_job(YTM_JOB_HEALTH, "", 0, false, NULL);
}

static void open_setup_cb(lv_event_t *e) {
	(void)e;
	if (ytm_configured()) {
		char short_host[96];
		ytm_format_short_host(ytm_get_bridge_url(), short_host, sizeof(short_host));
		lv_textarea_set_text(setup_url_field, short_host);
	} else {
		lv_textarea_set_text(setup_url_field, "");
	}
	lv_textarea_set_text(setup_tok_field, ytm_get_token());
	lv_label_set_text(setup_status_lbl, "Just type IP (http:// and :8765 added automatically)");
	lv_obj_set_style_text_color(setup_status_lbl, YTM_MUTED, 0);
	setup_editing_token = false;
	update_setup_tabs();
	refresh_saved_chip();
	switch_screen(ytm_setup_screen);
}

static void setup_submit_cb(lv_event_t *e) {
	(void)e;
	const char *url = setup_url_field ? lv_textarea_get_text(setup_url_field) : "";
	const char *tok = setup_tok_field ? lv_textarea_get_text(setup_tok_field) : "";
	if (!url || !url[0]) {
		toast_error("Enter bridge URL");
		return;
	}
	ytm_set_bridge_url(url);
	ytm_set_token(tok ? tok : "");
	toast_busy("Testing bridge...");
	start_job(YTM_JOB_HEALTH, "", 0, false, NULL);
}

static void search_submit_cb(lv_event_t *e) {
	(void)e;
	const char *text = search_field ? lv_textarea_get_text(search_field) : "";
	if (!text || !text[0]) return;
	toast_busy("Searching...");
	start_job(YTM_JOB_SEARCH, text, 0, false, NULL);
}

static void search_clear_cb(lv_event_t *e) {
	(void)e;
	if (search_field) lv_textarea_set_text(search_field, "");
}

// ---------------------------------------------------------------------------
// Clean Flexbox Component Builders (zero hard-coded Y overlap!)
// ---------------------------------------------------------------------------

static lv_obj_t *make_grid_tile(lv_obj_t *parent, int tile_w, const char *title, const char *sub, lv_color_t accent,
								lv_event_cb_t cb, lv_obj_t **sub_out) {
	lv_obj_t *card = lv_obj_create(parent);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, tile_w, 96);
	lv_obj_set_style_bg_color(card, theme()->surface, 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(card, 16, 0);
	lv_obj_set_style_pad_all(card, 14, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(card, 6, 0);
	lv_obj_set_clickable(card, true);
	lv_obj_add_event_cb(card, cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *bar = lv_obj_create(card);
	lv_obj_remove_style_all(bar);
	lv_obj_set_size(bar, 28, 5);
	lv_obj_set_style_radius(bar, 3, 0);
	lv_obj_set_style_bg_color(bar, accent, 0);
	lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
	decor_only(bar);

	lv_obj_t *tl = lv_label_create(card);
	lv_label_set_text(tl, title);
	lv_obj_set_style_text_font(tl, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(tl, theme()->text_primary, 0);
	lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
	lv_obj_set_width(tl, lv_pct(100));
	decor_only(tl);

	lv_obj_t *sl = lv_label_create(card);
	lv_label_set_text(sl, sub);
	lv_obj_set_style_text_font(sl, &font_ui_16, 0);
	lv_obj_set_style_text_color(sl, YTM_MUTED, 0);
	lv_label_set_long_mode(sl, LV_LABEL_LONG_DOT);
	lv_obj_set_width(sl, lv_pct(100));
	decor_only(sl);

	if (sub_out) *sub_out = sl;
	return card;
}

static lv_obj_t *make_compact_row(lv_obj_t *parent, const char *title, const char *sub, lv_color_t accent,
								  lv_event_cb_t cb, lv_obj_t **sub_out) {
	lv_obj_t *row = lv_obj_create(parent);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_color(row, theme()->surface, 0);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(row, 16, 0);
	lv_obj_set_style_pad_hor(row, 16, 0);
	lv_obj_set_style_pad_ver(row, 14, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(row, 12, 0);
	lv_obj_set_clickable(row, true);
	lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *left = lv_obj_create(row);
	lv_obj_remove_style_all(left);
	lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(left, 12, 0);
	decor_only(left);

	lv_obj_t *dot = lv_obj_create(left);
	lv_obj_remove_style_all(dot);
	lv_obj_set_size(dot, 10, 10);
	lv_obj_set_style_radius(dot, 5, 0);
	lv_obj_set_style_bg_color(dot, accent, 0);
	lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
	decor_only(dot);

	lv_obj_t *tl = lv_label_create(left);
	lv_label_set_text(tl, title);
	lv_obj_set_style_text_font(tl, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(tl, theme()->text_primary, 0);
	decor_only(tl);

	lv_obj_t *sl = lv_label_create(row);
	lv_label_set_text(sl, sub);
	lv_obj_set_style_text_font(sl, &font_ui_16, 0);
	lv_obj_set_style_text_color(sl, YTM_MUTED, 0);
	decor_only(sl);

	if (sub_out) *sub_out = sl;
	return row;
}

static void screen_loaded_cb(lv_event_t *e) {
	(void)e;
	refresh_hub();
}

void ytmpage_init(gui_config_t *cfg) {
	g_cfg = cfg;
	int w = cfg->screen_width;
	int h = cfg->screen_height;
	int top_y = cfg->top_bar_height + cfg->padding + 68;
	int inner_w = w - 32;
	int tile_w = (inner_w - 10) / 2;

	// =========================================================================
	// 1. Main Screen (Progressive Disclosure: Clean Onboarding OR Compact Hub)
	// =========================================================================
	ytm_screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(ytm_screen, theme()->screen_bg, 0);
	lv_obj_add_event_cb(ytm_screen, screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	switcher_attach_back_gesture(ytm_screen);
	settingsrow_title(ytm_screen, cfg, "YT Music");

	// --- Onboarding (shown when NOT configured yet — zero clutter!) ---
	hub_onboarding = lv_obj_create(ytm_screen);
	lv_obj_remove_style_all(hub_onboarding);
	lv_obj_set_size(hub_onboarding, inner_w, h - top_y - 24);
	lv_obj_set_pos(hub_onboarding, 16, top_y);
	lv_obj_set_flex_flow(hub_onboarding, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(hub_onboarding, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(hub_onboarding, 18, 0);

	lv_obj_t *hero_img = lv_image_create(hub_onboarding);
	lv_image_set_src(hero_img, &icon_ytm_hero);

	lv_obj_t *h_title = lv_label_create(hub_onboarding);
	lv_label_set_text(h_title, "YouTube Music");
	lv_obj_set_style_text_font(h_title, &font_ui_24_bold, 0);
	lv_obj_set_style_text_color(h_title, theme()->text_primary, 0);

	lv_obj_t *h_desc = lv_label_create(hub_onboarding);
	lv_label_set_text(h_desc,
					  "Connect your phone (Termux) or PC bridge to unlock your mixes, radio & offline sync.");
	lv_obj_set_style_text_font(h_desc, &font_ui_16, 0);
	lv_obj_set_style_text_color(h_desc, YTM_MUTED, 0);
	lv_label_set_long_mode(h_desc, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(h_desc, inner_w - 24);
	lv_obj_set_style_text_align(h_desc, LV_TEXT_ALIGN_CENTER, 0);

	lv_obj_t *cta = lv_obj_create(hub_onboarding);
	lv_obj_remove_style_all(cta);
	lv_obj_set_size(cta, 236, 54);
	lv_obj_set_style_radius(cta, 27, 0);
	lv_obj_set_style_bg_color(cta, YTM_RED, 0);
	lv_obj_set_style_bg_opa(cta, LV_OPA_COVER, 0);
	lv_obj_set_clickable(cta, true);
	lv_obj_add_event_cb(cta, open_setup_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *cta_l = lv_label_create(cta);
	lv_label_set_text(cta_l, "Connect Bridge");
	lv_obj_set_style_text_font(cta_l, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(cta_l, lv_color_white(), 0);
	lv_obj_center(cta_l);
	decor_only(cta_l);

	hub_onb_offline_btn = lv_obj_create(hub_onboarding);
	lv_obj_remove_style_all(hub_onb_offline_btn);
	lv_obj_set_size(hub_onb_offline_btn, 236, 48);
	lv_obj_set_style_radius(hub_onb_offline_btn, 24, 0);
	lv_obj_set_style_bg_color(hub_onb_offline_btn, theme()->surface, 0);
	lv_obj_set_style_bg_opa(hub_onb_offline_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(hub_onb_offline_btn, true);
	lv_obj_add_event_cb(hub_onb_offline_btn, open_offline_cb, LV_EVENT_CLICKED, NULL);
	hub_onb_offline_lbl = lv_label_create(hub_onb_offline_btn);
	lv_label_set_text(hub_onb_offline_lbl, "Cached Offline");
	lv_obj_set_style_text_font(hub_onb_offline_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(hub_onb_offline_lbl, YTM_GREEN, 0);
	lv_obj_center(hub_onb_offline_lbl);
	decor_only(hub_onb_offline_lbl);

	// --- Connected Hub (clean 2x2 grid + compact bridge & prefs rows) ---
	hub_connected = lv_obj_create(ytm_screen);
	lv_obj_remove_style_all(hub_connected);
	lv_obj_set_size(hub_connected, inner_w, h - top_y - 12);
	lv_obj_set_pos(hub_connected, 16, top_y);
	lv_obj_set_flex_flow(hub_connected, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(hub_connected, 12, 0);
	lv_obj_set_style_pad_bottom(hub_connected, 16, 0);
	lv_obj_set_scroll_dir(hub_connected, LV_DIR_VER);

	// Active Bridge Card (tappable -> Setup)
	lv_obj_t *scard = lv_obj_create(hub_connected);
	lv_obj_remove_style_all(scard);
	lv_obj_set_size(scard, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_color(scard, theme()->surface, 0);
	lv_obj_set_style_bg_opa(scard, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(scard, 16, 0);
	lv_obj_set_style_pad_all(scard, 14, 0);
	lv_obj_set_flex_flow(scard, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(scard, 6, 0);
	lv_obj_set_clickable(scard, true);
	lv_obj_add_event_cb(scard, open_setup_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *s_top = lv_obj_create(scard);
	lv_obj_remove_style_all(s_top);
	lv_obj_set_size(s_top, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(s_top, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s_top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(s_top, 8, 0);
	decor_only(s_top);

	hub_conn_dot = lv_obj_create(s_top);
	lv_obj_remove_style_all(hub_conn_dot);
	lv_obj_set_size(hub_conn_dot, 10, 10);
	lv_obj_set_style_radius(hub_conn_dot, 5, 0);
	lv_obj_set_style_bg_color(hub_conn_dot, YTM_AMBER, 0);
	lv_obj_set_style_bg_opa(hub_conn_dot, LV_OPA_COVER, 0);
	decor_only(hub_conn_dot);

	hub_conn_state_lbl = lv_label_create(s_top);
	lv_label_set_text(hub_conn_state_lbl, "Tap to test / edit");
	lv_obj_set_style_text_font(hub_conn_state_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(hub_conn_state_lbl, YTM_AMBER, 0);
	lv_label_set_long_mode(hub_conn_state_lbl, LV_LABEL_LONG_DOT);
	lv_obj_set_flex_grow(hub_conn_state_lbl, 1);
	decor_only(hub_conn_state_lbl);

	hub_url_lbl = lv_label_create(scard);
	lv_label_set_text(hub_url_lbl, "");
	lv_obj_set_style_text_font(hub_url_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(hub_url_lbl, theme()->text_primary, 0);
	lv_label_set_long_mode(hub_url_lbl, LV_LABEL_LONG_DOT);
	lv_obj_set_width(hub_url_lbl, lv_pct(100));
	decor_only(hub_url_lbl);

	// Clean 2x2 Primary Grid
	lv_obj_t *grid = lv_obj_create(hub_connected);
	lv_obj_remove_style_all(grid);
	lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_column(grid, 10, 0);
	lv_obj_set_style_pad_row(grid, 10, 0);

	make_grid_tile(grid, tile_w, "Quick Picks", "Mixes & Home", YTM_RED, open_home_cb, NULL);
	make_grid_tile(grid, tile_w, "Playlists", "Likes & Saved", YTM_RED, open_playlists_cb, NULL);
	make_grid_tile(grid, tile_w, "Search", "Songs & Radio", YTM_BLUE, open_search_cb, NULL);
	make_grid_tile(grid, tile_w, "Offline", "0", YTM_GREEN, open_offline_cb, &hub_off_sub_lbl);

	// Compact secondary rows
	make_compact_row(hub_connected, "Sync Daily Mix", "20 picks", YTM_GREEN, sync_offline_cb, NULL);
	make_compact_row(hub_connected, "Quality", "AAC 128", YTM_AMBER, toggle_quality_cb, &hub_qual_lbl);
	hub_clear_row = make_compact_row(hub_connected, "Clear Cache", "", YTM_RED, clear_cache_cb, &hub_clear_sub_lbl);

	// =========================================================================
	// 2. Reusable List Screen (native settingsrow_title + flex body)
	// =========================================================================
	ytm_list_screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(ytm_list_screen, theme()->screen_bg, 0);
	switcher_attach_back_gesture(ytm_list_screen);
	list_title_lbl = settingsrow_title(ytm_list_screen, cfg, "YT Music");

	lv_obj_t *list_body = lv_obj_create(ytm_list_screen);
	lv_obj_remove_style_all(list_body);
	lv_obj_set_size(list_body, w - 24, h - top_y - 8);
	lv_obj_set_pos(list_body, 12, top_y);
	lv_obj_set_flex_flow(list_body, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(list_body, 8, 0);

	list_status_lbl = lv_label_create(list_body);
	lv_label_set_text(list_status_lbl, "");
	lv_obj_set_style_text_font(list_status_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(list_status_lbl, YTM_MUTED, 0);
	lv_obj_set_style_pad_hor(list_status_lbl, 6, 0);

	list_action_bar = lv_obj_create(list_body);
	lv_obj_remove_style_all(list_action_bar);
	lv_obj_set_size(list_action_bar, lv_pct(100), 44);
	lv_obj_set_flex_flow(list_action_bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(list_action_bar, 10, 0);
	lv_obj_set_hidden(list_action_bar, true);

	lv_obj_t *pa_btn = lv_obj_create(list_action_bar);
	lv_obj_remove_style_all(pa_btn);
	lv_obj_set_height(pa_btn, 44);
	lv_obj_set_flex_grow(pa_btn, 1);
	lv_obj_set_style_radius(pa_btn, 12, 0);
	lv_obj_set_style_bg_color(pa_btn, YTM_RED, 0);
	lv_obj_set_style_bg_opa(pa_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(pa_btn, true);
	lv_obj_add_event_cb(pa_btn, play_all_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *pa_l = lv_label_create(pa_btn);
	lv_label_set_text(pa_l, "Play All");
	lv_obj_set_style_text_font(pa_l, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(pa_l, lv_color_white(), 0);
	lv_obj_center(pa_l);
	decor_only(pa_l);

	lv_obj_t *sh_btn = lv_obj_create(list_action_bar);
	lv_obj_remove_style_all(sh_btn);
	lv_obj_set_height(sh_btn, 44);
	lv_obj_set_flex_grow(sh_btn, 1);
	lv_obj_set_style_radius(sh_btn, 12, 0);
	lv_obj_set_style_bg_color(sh_btn, YTM_BTN_DARK, 0);
	lv_obj_set_style_bg_opa(sh_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(sh_btn, true);
	lv_obj_add_event_cb(sh_btn, shuffle_play_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *sh_l = lv_label_create(sh_btn);
	lv_label_set_text(sh_l, "Shuffle");
	lv_obj_set_style_text_font(sh_l, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(sh_l, lv_color_white(), 0);
	lv_obj_center(sh_l);
	decor_only(sh_l);

	list_scroll = lv_obj_create(list_body);
	lv_obj_remove_style_all(list_scroll);
	lv_obj_set_width(list_scroll, lv_pct(100));
	lv_obj_set_flex_grow(list_scroll, 1);
	lv_obj_set_flex_flow(list_scroll, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(list_scroll, 8, 0);
	lv_obj_set_style_pad_bottom(list_scroll, 12, 0);
	lv_obj_set_scroll_dir(list_scroll, LV_DIR_VER);

	// =========================================================================
	// 3. Setup Screen (single visible textarea -> zero keyboard collision!)
	// =========================================================================
	ytm_setup_screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(ytm_setup_screen, theme()->screen_bg, 0);
	switcher_attach_back_gesture(ytm_setup_screen);
	settingsrow_title(ytm_setup_screen, cfg, "Bridge Setup");

	lv_obj_t *setup_body = lv_obj_create(ytm_setup_screen);
	lv_obj_remove_style_all(setup_body);
	lv_obj_set_size(setup_body, inner_w, h - top_y - 268);
	lv_obj_set_pos(setup_body, 16, top_y);
	lv_obj_set_flex_flow(setup_body, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(setup_body, 12, 0);

	lv_obj_t *tab_row = lv_obj_create(setup_body);
	lv_obj_remove_style_all(tab_row);
	lv_obj_set_size(tab_row, lv_pct(100), 42);
	lv_obj_set_flex_flow(tab_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(tab_row, 10, 0);

	setup_tab_url = lv_obj_create(tab_row);
	lv_obj_remove_style_all(setup_tab_url);
	lv_obj_set_height(setup_tab_url, 42);
	lv_obj_set_flex_grow(setup_tab_url, 1);
	lv_obj_set_style_radius(setup_tab_url, 12, 0);
	lv_obj_set_style_bg_color(setup_tab_url, YTM_RED, 0);
	lv_obj_set_style_bg_opa(setup_tab_url, LV_OPA_COVER, 0);
	lv_obj_set_clickable(setup_tab_url, true);
	lv_obj_add_event_cb(setup_tab_url, select_url_tab_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *tu_l = lv_label_create(setup_tab_url);
	lv_label_set_text(tu_l, "Bridge URL");
	lv_obj_set_style_text_font(tu_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(tu_l, lv_color_white(), 0);
	lv_obj_center(tu_l);
	decor_only(tu_l);

	setup_tab_tok = lv_obj_create(tab_row);
	lv_obj_remove_style_all(setup_tab_tok);
	lv_obj_set_height(setup_tab_tok, 42);
	lv_obj_set_flex_grow(setup_tab_tok, 1);
	lv_obj_set_style_radius(setup_tab_tok, 12, 0);
	lv_obj_set_style_bg_color(setup_tab_tok, YTM_BTN_DARK, 0);
	lv_obj_set_style_bg_opa(setup_tab_tok, LV_OPA_COVER, 0);
	lv_obj_set_clickable(setup_tab_tok, true);
	lv_obj_add_event_cb(setup_tab_tok, select_tok_tab_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *tt_l = lv_label_create(setup_tab_tok);
	lv_label_set_text(tt_l, "Token (opt)");
	lv_obj_set_style_text_font(tt_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(tt_l, lv_color_white(), 0);
	lv_obj_center(tt_l);
	decor_only(tt_l);

	setup_url_field = lv_textarea_create(setup_body);
	lv_textarea_set_one_line(setup_url_field, true);
	lv_textarea_set_placeholder_text(setup_url_field, "192.168.1.138 (auto http:// & :8765)");
	lv_obj_set_size(setup_url_field, lv_pct(100), 54);

	setup_tok_field = lv_textarea_create(setup_body);
	lv_textarea_set_one_line(setup_tok_field, true);
	lv_textarea_set_placeholder_text(setup_tok_field, "Optional Bearer token");
	lv_obj_set_size(setup_tok_field, lv_pct(100), 54);
	keyboard_style_password(setup_tok_field, 0);
	lv_obj_set_hidden(setup_tok_field, true);

	// 1-tap auto-connect chips (Saved IP + Android Hotspot default)
	lv_obj_t *chip_row = lv_obj_create(setup_body);
	lv_obj_remove_style_all(chip_row);
	lv_obj_set_size(chip_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(chip_row, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_column(chip_row, 8, 0);
	lv_obj_set_style_pad_row(chip_row, 8, 0);

	setup_saved_btn = lv_obj_create(chip_row);
	lv_obj_remove_style_all(setup_saved_btn);
	lv_obj_set_size(setup_saved_btn, LV_SIZE_CONTENT, 38);
	lv_obj_set_style_pad_hor(setup_saved_btn, 14, 0);
	lv_obj_set_style_radius(setup_saved_btn, 19, 0);
	lv_obj_set_style_bg_color(setup_saved_btn, YTM_GREEN, 0);
	lv_obj_set_style_bg_opa(setup_saved_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(setup_saved_btn, true);
	lv_obj_add_event_cb(setup_saved_btn, connect_saved_cb, LV_EVENT_CLICKED, NULL);
	setup_saved_lbl = lv_label_create(setup_saved_btn);
	lv_label_set_text(setup_saved_lbl, "Connect Saved");
	lv_obj_set_style_text_font(setup_saved_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(setup_saved_lbl, lv_color_make(12, 24, 16), 0);
	lv_obj_center(setup_saved_lbl);
	decor_only(setup_saved_lbl);

	lv_obj_t *hs_btn = lv_obj_create(chip_row);
	lv_obj_remove_style_all(hs_btn);
	lv_obj_set_size(hs_btn, LV_SIZE_CONTENT, 38);
	lv_obj_set_style_pad_hor(hs_btn, 14, 0);
	lv_obj_set_style_radius(hs_btn, 19, 0);
	lv_obj_set_style_bg_color(hs_btn, YTM_BTN_DARK, 0);
	lv_obj_set_style_bg_opa(hs_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(hs_btn, true);
	lv_obj_add_event_cb(hs_btn, connect_hotspot_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *hs_lbl = lv_label_create(hs_btn);
	lv_label_set_text(hs_lbl, "Hotspot .43.1");
	lv_obj_set_style_text_font(hs_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(hs_lbl, lv_color_white(), 0);
	lv_obj_center(hs_lbl);
	decor_only(hs_lbl);

	setup_status_lbl = lv_label_create(setup_body);
	lv_label_set_text(setup_status_lbl, "Just type IP (http:// and :8765 added automatically)");
	lv_obj_set_style_text_font(setup_status_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(setup_status_lbl, YTM_MUTED, 0);
	lv_label_set_long_mode(setup_status_lbl, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(setup_status_lbl, lv_pct(100));

	setup_kb = keyboard_create(ytm_setup_screen, w, 260, setup_url_field, NULL, "OK", setup_submit_cb, NULL);

	// =========================================================================
	// 4. Search Screen
	// =========================================================================
	ytm_search_screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(ytm_search_screen, theme()->screen_bg, 0);
	switcher_attach_back_gesture(ytm_search_screen);
	settingsrow_title(ytm_search_screen, cfg, "Search");

	lv_obj_t *srow = lv_obj_create(ytm_search_screen);
	lv_obj_remove_style_all(srow);
	lv_obj_set_size(srow, inner_w, 54);
	lv_obj_set_pos(srow, 16, top_y + 10);
	lv_obj_set_flex_flow(srow, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(srow, 10, 0);

	search_field = lv_textarea_create(srow);
	lv_textarea_set_one_line(search_field, true);
	lv_textarea_set_placeholder_text(search_field, "Song, artist or mood...");
	lv_obj_set_height(search_field, 54);
	lv_obj_set_flex_grow(search_field, 1);

	lv_obj_t *clr_btn = lv_obj_create(srow);
	lv_obj_remove_style_all(clr_btn);
	lv_obj_set_size(clr_btn, 54, 54);
	lv_obj_set_style_radius(clr_btn, 12, 0);
	lv_obj_set_style_bg_color(clr_btn, YTM_BTN_DARK, 0);
	lv_obj_set_style_bg_opa(clr_btn, LV_OPA_COVER, 0);
	lv_obj_set_clickable(clr_btn, true);
	lv_obj_add_event_cb(clr_btn, search_clear_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *clr_l = lv_label_create(clr_btn);
	lv_label_set_text(clr_l, "X");
	lv_obj_set_style_text_font(clr_l, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(clr_l, lv_color_white(), 0);
	lv_obj_center(clr_l);
	decor_only(clr_l);

	search_kb = keyboard_create(ytm_search_screen, w, 260, search_field, &icon_search, NULL, search_submit_cb, NULL);

	theme_register_refresh(on_theme_refresh);
	device_state_add_prepare_cb(ytmpage_prepare_track);
	refresh_hub();
}
