#include "ytmcache.h"

#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "src/system/decode/growfile.h"
#include "src/system/net/http.h"
#include "src/system/streaming/streamturn.h"

#define YTM_FETCH_TIMEOUT_SECS 30 // Headroom for yt-dlp extract + remux + full download over phone hotspot
#define YTM_PREBUF_WAIT_SECS 45   // Hard ceiling so Buffering... can never hang forever
#define YTM_FETCH_CHUNK 16384
#define YTM_THUMB_MAX_BYTES (64 * 1024) // Server resizes to <= 240x240 JPEG
#define YTM_THREAD_STACK_BYTES (256 * 1024) // Matches abs/msrvdl/podcastdl stack headroom for http+TLS
#define YTM_PRUNE_MAX_ITEMS 64

static inline void cache_trim_heap(void) {
#ifdef __GLIBC__
	malloc_trim(0);
#endif
}

static size_t ytm_stack_size(void) {
	size_t s = YTM_THREAD_STACK_BYTES;
#ifdef PTHREAD_STACK_MIN
	if (s < (size_t)PTHREAD_STACK_MIN) {
		s = (size_t)PTHREAD_STACK_MIN;
	}
#endif
	return s;
}

static char cache_dir[512];
static pthread_mutex_t dl_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t dl_cond = PTHREAD_COND_INITIALIZER;
static bool dl_running;
static bool dl_abandon;
static bool dl_prebuf_done;
static bool dl_prebuf_ok;
static http_stream_t *active_stream_ptr;

static pthread_mutex_t err_lock = PTHREAD_MUTEX_INITIALIZER;
static char last_error[160];

static void set_error(const char *msg) {
	pthread_mutex_lock(&err_lock);
	snprintf(last_error, sizeof(last_error), "%s", msg ? msg : "");
	pthread_mutex_unlock(&err_lock);
}
const char *ytmcache_last_error(void) {
	static __thread char snap[160];
	pthread_mutex_lock(&err_lock);
	snprintf(snap, sizeof(snap), "%s", last_error);
	pthread_mutex_unlock(&err_lock);
	return snap;
}

static void register_abandon_once(void) {
	static bool done;
	if (!done) {
		done = true;
		streamturn_register_abandon(ytmcache_abandon_all);
	}
}

void ytmcache_set_root(const char *sd_root) {
	register_abandon_once();
	if (!sd_root || !sd_root[0]) {
		cache_dir[0] = '\0';
		return;
	}
	snprintf(cache_dir, sizeof(cache_dir), "%s/%s", sd_root, YTMCACHE_DIR);
}

bool ytmcache_ready(void) { return cache_dir[0] != '\0'; }
const char *ytmcache_dir(void) { return cache_dir; }

static void marker_path(const char *path, char *out, size_t size) {
	snprintf(out, size, "%.500s.incompleto", path);
}

static bool is_audio_ext(const char *name) {
	const char *dot = strrchr(name, '.');
	if (!dot) {
		return false;
	}
	return strcmp(dot, ".m4a") == 0 || strcmp(dot, ".ogg") == 0 || strcmp(dot, ".mp3") == 0 || strcmp(dot, ".wav") == 0;
}

static void ensure_dir(const char *dir) {
	char tmp[512];
	snprintf(tmp, sizeof(tmp), "%s", dir);
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			mkdir(tmp, 0755);
			*p = '/';
		}
	}
	mkdir(tmp, 0755);
}

static bool has_free_space(void) {
	if (!ytmcache_ready()) {
		return false;
	}
	ensure_dir(cache_dir);
	struct statvfs vfs;
	if (statvfs(cache_dir, &vfs) != 0) {
		return true;
	}
	unsigned long long free_bytes = (unsigned long long)vfs.f_bavail * (unsigned long long)vfs.f_frsize;
	if (free_bytes < YTMCACHE_MIN_FREE_BYTES) {
		set_error("SD free space below 500 MB");
		return false;
	}
	return true;
}

void ytmcache_path(const char *video_id, const char *ext, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	if (!ytmcache_ready() || !ytm_valid_id(video_id)) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%.420s/%s.%s", cache_dir, video_id, (ext && ext[0]) ? ext : "m4a");
}

bool ytmcache_has(const char *video_id, const char *ext, char *out, size_t size) {
	char path[512];
	ytmcache_path(video_id, ext, path, sizeof(path));
	if (!path[0]) {
		return false;
	}
	char marker[544];
	marker_path(path, marker, sizeof(marker));
	struct stat st;
	if (stat(marker, &st) == 0) {
		return false;
	}
	if (stat(path, &st) != 0 || st.st_size <= 0) {
		return false;
	}
	if (out && size) {
		snprintf(out, size, "%s", path);
	}
	return true;
}

bool ytmcache_find(const char *video_id, char *out, size_t size) {
	static const char *const exts[] = {"m4a", "ogg", "wav", "mp3"};
	for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
		if (ytmcache_has(video_id, exts[i], out, size)) {
			return true;
		}
	}
	return false;
}

static bool has_dotdot_segment(const char *p) {
	const char *s = p;
	while (*s) {
		while (*s == '/') s++;
		if (!*s) break;
		const char *start = s;
		while (*s && *s != '/') s++;
		size_t len = (size_t)(s - start);
		if ((len == 2 && start[0] == '.' && start[1] == '.') || (len == 1 && start[0] == '.')) {
			return true;
		}
	}
	return false;
}

bool ytmcache_owns(const char *path) {
	if (!path || !cache_dir[0]) {
		return false;
	}
	if (has_dotdot_segment(path)) {
		return false;
	}
	char root_real[PATH_MAX];
	const char *root = realpath(cache_dir, root_real) ? root_real : cache_dir;
	size_t n = strlen(root);
	if (n == 0) {
		return false;
	}
	char path_real[PATH_MAX];
	if (realpath(path, path_real)) {
		return strncmp(path_real, root, n) == 0 && path_real[n] == '/' && strchr(path_real + n + 1, '/') == NULL;
	}
	return strncmp(path, root, n) == 0 && path[n] == '/' && strchr(path + n + 1, '/') == NULL;
}

bool ytmcache_id_from_path(const char *path, char *out, size_t size) {
	if (!out || size == 0 || !ytmcache_owns(path)) {
		return false;
	}
	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;
	const char *dot = strrchr(base, '.');
	size_t len = dot ? (size_t)(dot - base) : strlen(base);
	if (len == 0 || len >= size) {
		return false;
	}
	memcpy(out, base, len);
	out[len] = '\0';
	return ytm_valid_id(out);
}

static void remove_paired_sidecars(const char *audio_path) {
	char tags[544];
	snprintf(tags, sizeof(tags), "%.500s.tags", audio_path);
	unlink(tags);
	char vid[YTM_ID_MAX];
	if (ytmcache_id_from_path(audio_path, vid, sizeof(vid))) {
		char jpg[544];
		snprintf(jpg, sizeof(jpg), "%.420s/%s.jpg", cache_dir, vid);
		unlink(jpg);
	}
}

static void prune_cache_if_needed(const char *protect_path) {
	if (!ytmcache_ready()) {
		return;
	}
	DIR *d = opendir(cache_dir);
	if (!d) {
		return;
	}
	typedef struct {
		char name[48]; // Basename only (<videoId>.<ext>) -> ~3.8 KB total vs 67 KB!
		time_t mtime;
		long size;
	} entry_t;
	entry_t items[YTM_PRUNE_MAX_ITEMS];
	int count = 0;
	long total = 0;
	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		if (de->d_name[0] == '.') {
			continue;
		}
		char full[512];
		snprintf(full, sizeof(full), "%.440s/%.64s", cache_dir, de->d_name);
		struct stat st;
		if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
			continue;
		}
		total += (long)st.st_size;
		if (!is_audio_ext(de->d_name)) {
			continue;
		}
		if (protect_path && strcmp(full, protect_path) == 0) {
			continue;
		}
		if (count < YTM_PRUNE_MAX_ITEMS) {
			snprintf(items[count].name, sizeof(items[count].name), "%.47s", de->d_name);
			items[count].mtime = st.st_mtime;
			items[count].size = (long)st.st_size;
			count++;
		}
	}
	closedir(d);

	while (total > YTMCACHE_MAX_BYTES && count > 0) {
		int oldest = 0;
		for (int i = 1; i < count; i++) {
			if (items[i].mtime < items[oldest].mtime) {
				oldest = i;
			}
		}
		char full[512];
		snprintf(full, sizeof(full), "%.440s/%.64s", cache_dir, items[oldest].name);
		unlink(full);
		remove_paired_sidecars(full);
		total -= items[oldest].size;
		items[oldest] = items[--count];
	}
}

static void read_tags_sidecar(const char *audio_path, ytm_track_t *t) {
	char tags_path[544];
	snprintf(tags_path, sizeof(tags_path), "%.500s.tags", audio_path);
	FILE *f = fopen(tags_path, "r");
	if (!f) {
		return;
	}
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
			line[--n] = '\0';
		}
		if (strncmp(line, "title=", 6) == 0) {
			snprintf(t->title, sizeof(t->title), "%.127s", line + 6);
		} else if (strncmp(line, "artist=", 7) == 0) {
			snprintf(t->artist, sizeof(t->artist), "%.95s", line + 7);
		} else if (strncmp(line, "album=", 6) == 0) {
			snprintf(t->album, sizeof(t->album), "%.127s", line + 6);
		}
	}
	fclose(f);
}

int ytmcache_list_offline(ytm_track_t *out, int max) {
	if (!out || max <= 0 || !ytmcache_ready()) {
		return 0;
	}
	DIR *d = opendir(cache_dir);
	if (!d) {
		return 0;
	}
	int count = 0;
	struct dirent *de;
	while ((de = readdir(d)) != NULL && count < max) {
		if (de->d_name[0] == '.' || !is_audio_ext(de->d_name)) {
			continue;
		}
		char full[512];
		snprintf(full, sizeof(full), "%.440s/%.64s", cache_dir, de->d_name);
		char marker[544];
		marker_path(full, marker, sizeof(marker));
		struct stat st;
		if (stat(marker, &st) == 0 || stat(full, &st) != 0 || st.st_size <= 0) {
			continue;
		}
		ytm_track_t t;
		memset(&t, 0, sizeof(t));
		if (!ytmcache_id_from_path(full, t.id, sizeof(t.id))) {
			continue;
		}
		read_tags_sidecar(full, &t);
		if (!t.title[0]) {
			snprintf(t.title, sizeof(t.title), "%s", t.id);
		}
		if (!t.artist[0]) {
			snprintf(t.artist, sizeof(t.artist), "Cached Offline");
		}
		out[count++] = t;
	}
	closedir(d);
	return count;
}

void ytmcache_stats(int *count_out, unsigned long long *bytes_out) {
	int count = 0;
	unsigned long long bytes = 0;
	if (ytmcache_ready()) {
		DIR *d = opendir(cache_dir);
		if (d) {
			struct dirent *de;
			while ((de = readdir(d)) != NULL) {
				if (de->d_name[0] == '.') {
					continue;
				}
				char full[512];
				snprintf(full, sizeof(full), "%.440s/%.64s", cache_dir, de->d_name);
				struct stat st;
				if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
					continue;
				}
				bytes += (unsigned long long)st.st_size;
				if (is_audio_ext(de->d_name)) {
					char marker[544];
					marker_path(full, marker, sizeof(marker));
					struct stat mst;
					if (stat(marker, &mst) != 0 && st.st_size > 0) {
						count++;
					}
				}
			}
			closedir(d);
		}
	}
	if (count_out) {
		*count_out = count;
	}
	if (bytes_out) {
		*bytes_out = bytes;
	}
}

void ytmcache_write_sidecars(const char *video_id, const char *ext, const char *title, const char *artist,
							 const char *album, const char *thumb_url) {
	if (!ytmcache_ready() || !ytm_valid_id(video_id)) {
		return;
	}
	ensure_dir(cache_dir);
	char audio_path[512];
	ytmcache_path(video_id, ext, audio_path, sizeof(audio_path));

	char tags_tmp[544];
	char tags_final[544];
	snprintf(tags_final, sizeof(tags_final), "%.500s.tags", audio_path);
	snprintf(tags_tmp, sizeof(tags_tmp), "%.500s.tags.tmp", audio_path);
	FILE *f = fopen(tags_tmp, "w");
	if (f) {
		fprintf(f, "title=%s\nartist=%s\nalbum=%s\n", title ? title : "", artist ? artist : "", album ? album : "");
		fclose(f);
		rename(tags_tmp, tags_final);
	}

	if (thumb_url && thumb_url[0]) {
		char jpg_final[544];
		snprintf(jpg_final, sizeof(jpg_final), "%.420s/%s.jpg", cache_dir, video_id);
		struct stat st;
		if (stat(jpg_final, &st) != 0 || st.st_size <= 0) {
			char *img = NULL;
			size_t img_len = 0;
			if (http_get(thumb_url, &img, &img_len, YTM_THUMB_MAX_BYTES, 8) && img && img_len > 128) {
				char jpg_tmp[544];
				snprintf(jpg_tmp, sizeof(jpg_tmp), "%.420s/%s.jpg.tmp", cache_dir, video_id);
				FILE *jf = fopen(jpg_tmp, "wb");
				if (jf) {
					fwrite(img, 1, img_len, jf);
					fclose(jf);
					rename(jpg_tmp, jpg_final);
				}
			}
			free(img);
			cache_trim_heap();
		}
	}
}

typedef struct {
	char url[YTM_URL_MAX + 256];
	char path[512];
	char video_id[YTM_ID_MAX];
	char ext[8];
	char title[YTM_TITLE_MAX];
	char artist[YTM_NAME_MAX];
	char album[YTM_TITLE_MAX];
	char thumb_url[YTM_URL_MAX + 128];
	int duration;
	bool wait_full;
	// Kept inside the single heap job struct so dl_worker's thread stack stays tiny.
	http_stream_t st;
	unsigned char chunk[YTM_FETCH_CHUNK];
} ytm_dl_job_t;

static void dl_wait_idle_locked(int max_ms) {
	int waited = 0;
	while (dl_running && waited < max_ms) {
		pthread_mutex_unlock(&dl_lock);
		usleep(20000);
		waited += 20;
		pthread_mutex_lock(&dl_lock);
	}
}

static void *dl_worker(void *arg) {
	ytm_dl_job_t *job = (ytm_dl_job_t *)arg;
	char marker[544];
	marker_path(job->path, marker, sizeof(marker));

	streamturn_acquire();

	pthread_mutex_lock(&dl_lock);
	bool aborted = dl_abandon;
	pthread_mutex_unlock(&dl_lock);
	if (aborted) {
		streamturn_release();
		pthread_mutex_lock(&dl_lock);
		dl_running = false;
		dl_prebuf_done = true;
		dl_prebuf_ok = false;
		pthread_cond_broadcast(&dl_cond);
		pthread_mutex_unlock(&dl_lock);
		free(job);
		cache_trim_heap();
		return NULL;
	}

	memset(&job->st, 0, sizeof(job->st));
	if (!http_stream_open(&job->st, job->url, YTM_FETCH_TIMEOUT_SECS)) {
		const char *he = http_last_error();
		set_error(he && he[0] ? he : "Failed to open YTM audio stream");
		streamturn_release();
		pthread_mutex_lock(&dl_lock);
		dl_running = false;
		dl_prebuf_done = true;
		dl_prebuf_ok = false;
		pthread_cond_broadcast(&dl_cond);
		pthread_mutex_unlock(&dl_lock);
		free(job);
		cache_trim_heap();
		return NULL;
	}

	pthread_mutex_lock(&dl_lock);
	active_stream_ptr = &job->st;
	pthread_mutex_unlock(&dl_lock);

	FILE *mf = fopen(marker, "w");
	if (mf) {
		fclose(mf);
	}
	FILE *out = fopen(job->path, "wb");
	if (!out) {
		pthread_mutex_lock(&dl_lock);
		active_stream_ptr = NULL;
		pthread_mutex_unlock(&dl_lock);
		http_stream_close(&job->st);
		unlink(marker);
		streamturn_release();
		pthread_mutex_lock(&dl_lock);
		dl_running = false;
		dl_prebuf_done = true;
		dl_prebuf_ok = false;
		pthread_cond_broadcast(&dl_cond);
		pthread_mutex_unlock(&dl_lock);
		free(job);
		cache_trim_heap();
		return NULL;
	}

	growfile_announce(job->path, job->st.content_length > 0 ? job->st.content_length : 0);
	if (job->duration > 0) {
		growfile_announce_duration(job->path, (double)job->duration);
	}

	long total = 0;
	bool signaled = false;
	bool ok = true;

	for (;;) {
		pthread_mutex_lock(&dl_lock);
		aborted = dl_abandon;
		pthread_mutex_unlock(&dl_lock);
		if (aborted) {
			ok = false;
			break;
		}
		int n = http_stream_read(&job->st, job->chunk, (int)sizeof(job->chunk));
		if (n == 0) {
			break;
		}
		if (n < 0) {
			ok = false;
			break;
		}
		if (fwrite(job->chunk, 1, (size_t)n, out) != (size_t)n) {
			ok = false;
			break;
		}
		total += n;
		growfile_progress(job->path, total);

		// Note: mp4.c (pread) and opusdec.c (op_open_file) do not wait on growfile.
		// Only wake early if the caller explicitly opted into partial streaming (!wait_full).
		if (!job->wait_full && !signaled && total >= STREAM_PREBUFFER) {
			fflush(out);
			signaled = true;
			pthread_mutex_lock(&dl_lock);
			dl_prebuf_done = true;
			dl_prebuf_ok = true;
			pthread_cond_broadcast(&dl_cond);
			pthread_mutex_unlock(&dl_lock);
		}
	}

	fflush(out);
	fclose(out);
	pthread_mutex_lock(&dl_lock);
	active_stream_ptr = NULL;
	pthread_mutex_unlock(&dl_lock);
	http_stream_close(&job->st);
	// Reject truncated downloads when the server declared Content-Length (Wi-Fi drop / TCP reset)!
	if (ok && job->st.content_length > 0 && total < job->st.content_length) {
		set_error("Incomplete download (connection dropped)");
		ok = false;
	}
	growfile_finish(job->path, ok && total > 0);
	if (ok && total > 0) {
		unlink(marker);
		prune_cache_if_needed(job->path);
	} else {
		unlink(job->path);
		unlink(marker);
	}

	// Copy sidecar fields before clearing dl_running & releasing streamturn so
	// cover art fetch NEVER stalls playback start or the next skip!
	pthread_mutex_lock(&dl_lock);
	bool fetch_thumb = (ok && total > 0 && job->thumb_url[0] && !dl_abandon);
	pthread_mutex_unlock(&dl_lock);
	char side_vid[YTM_ID_MAX];
	char side_ext[8];
	char side_title[YTM_TITLE_MAX];
	char side_artist[YTM_NAME_MAX];
	char side_album[YTM_TITLE_MAX];
	char side_thumb[YTM_URL_MAX + 128];
	if (fetch_thumb) {
		snprintf(side_vid, sizeof(side_vid), "%s", job->video_id);
		snprintf(side_ext, sizeof(side_ext), "%s", job->ext);
		snprintf(side_title, sizeof(side_title), "%s", job->title);
		snprintf(side_artist, sizeof(side_artist), "%s", job->artist);
		snprintf(side_album, sizeof(side_album), "%s", job->album);
		snprintf(side_thumb, sizeof(side_thumb), "%s", job->thumb_url);
	}

	pthread_mutex_lock(&dl_lock);
	dl_running = false;
	if (!signaled) {
		dl_prebuf_done = true;
		dl_prebuf_ok = (ok && total > 0);
		pthread_cond_broadcast(&dl_cond);
	}
	pthread_mutex_unlock(&dl_lock);
	streamturn_release();
	free(job);

	if (fetch_thumb) {
		ytmcache_write_sidecars(side_vid, side_ext, side_title, side_artist, side_album, side_thumb);
	}
	cache_trim_heap();
	return NULL;
}

static bool start_job(const ytm_track_t *track, int quality, bool wait_full, bool preempt, char *out, size_t size) {
	if (!track || !ytm_valid_id(track->id) || !ytmcache_ready()) {
		set_error("YTM cache not ready");
		return false;
	}
	const char *ext = ytm_expected_ext(quality);
	if (ytmcache_has(track->id, ext, out, size)) {
		return true;
	}
	if (!has_free_space()) {
		return false;
	}
	ensure_dir(cache_dir);

	// Write tiny .tags immediately (<1 ms); cover JPEG downloads AFTER audio finishes!
	ytmcache_write_sidecars(track->id, ext, track->title, track->artist, track->album, NULL);

	ytm_dl_job_t *job = (ytm_dl_job_t *)calloc(1, sizeof(*job));
	if (!job) {
		set_error("Out of memory");
		return false;
	}
	char local_path[512];
	ytm_stream_url(track->id, quality, job->url, sizeof(job->url));
	ytmcache_path(track->id, ext, local_path, sizeof(local_path));
	snprintf(job->path, sizeof(job->path), "%s", local_path);
	snprintf(job->video_id, sizeof(job->video_id), "%s", track->id);
	snprintf(job->ext, sizeof(job->ext), "%s", ext);
	snprintf(job->title, sizeof(job->title), "%s", track->title);
	snprintf(job->artist, sizeof(job->artist), "%s", track->artist);
	snprintf(job->album, sizeof(job->album), "%s", track->album);
	ytm_thumb_url(track->id, job->thumb_url, sizeof(job->thumb_url));
	job->duration = track->duration;
	job->wait_full = wait_full;

	// Foreground playback preempts any running download and waits for dl_worker exit.
	// Background prefetch/sync (!preempt) yields immediately if a download is active.
	if (!preempt) {
		pthread_mutex_lock(&dl_lock);
		bool busy = dl_running;
		pthread_mutex_unlock(&dl_lock);
		if (busy) {
			free(job);
			set_error("Download busy");
			return false;
		}
	} else {
		streamturn_abandon_all();
		pthread_mutex_lock(&dl_lock);
		dl_abandon = true;
		if (active_stream_ptr) {
			http_stream_wake(active_stream_ptr);
		}
		dl_wait_idle_locked(5000);
		if (dl_running) {
			pthread_mutex_unlock(&dl_lock);
			free(job);
			set_error("Previous download still stopping");
			return false;
		}
		pthread_mutex_unlock(&dl_lock);
	}
	pthread_mutex_lock(&dl_lock);
	dl_abandon = false;
	dl_prebuf_done = false;
	dl_prebuf_ok = false;
	dl_running = true;
	pthread_mutex_unlock(&dl_lock);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, ytm_stack_size());
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_t tid;
	int rc = pthread_create(&tid, &attr, dl_worker, job);
	pthread_attr_destroy(&attr);
	if (rc != 0) {
		free(job);
		pthread_mutex_lock(&dl_lock);
		dl_running = false;
		pthread_mutex_unlock(&dl_lock);
		set_error("Could not start download thread");
		return false;
	}

	struct timespec deadline;
	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += YTM_PREBUF_WAIT_SECS;

	pthread_mutex_lock(&dl_lock);
	bool timed_out = false;
	while (!dl_prebuf_done) {
		int wrc = pthread_cond_timedwait(&dl_cond, &dl_lock, &deadline);
		if (wrc != 0 && !dl_prebuf_done) {
			timed_out = true;
			dl_abandon = true;
			if (active_stream_ptr) {
				http_stream_wake(active_stream_ptr);
			}
			break;
		}
	}
	bool ok = !timed_out && dl_prebuf_ok;
	pthread_mutex_unlock(&dl_lock);

	if (timed_out) {
		set_error("Timed out waiting for bridge audio");
	}
	if (ok && out && size) {
		snprintf(out, size, "%s", local_path);
	}
	return ok;
}

bool ytmcache_start(const ytm_track_t *track, int quality, char *out, size_t size) {
	// Wait for the complete audio file before handing it to audio_play() because
	// neither mp4.c (pread) nor opusdec.c (op_open_file) waits on growfile.
	// Over local phone/PC Wi-Fi a 3-5 MB track downloads in ~0.5-1.5s, matching
	// the exact playback path of green [SD] cached tracks.
	return start_job(track, quality, true, true, out, size);
}

bool ytmcache_download_full(const ytm_track_t *track, int quality) {
	char path[512];
	return start_job(track, quality, true, false, path, sizeof(path));
}

void ytmcache_abandon_all(void) {
	pthread_mutex_lock(&dl_lock);
	dl_abandon = true;
	if (active_stream_ptr) {
		http_stream_wake(active_stream_ptr);
	}
	pthread_mutex_unlock(&dl_lock);
}

void ytmcache_clear(void) {
	ytmcache_abandon_all();
	if (!ytmcache_ready()) {
		return;
	}
	pthread_mutex_lock(&dl_lock);
	dl_wait_idle_locked(2500);
	pthread_mutex_unlock(&dl_lock);

	DIR *d = opendir(cache_dir);
	if (!d) {
		return;
	}
	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		if (de->d_name[0] == '.') {
			continue;
		}
		char full[512];
		snprintf(full, sizeof(full), "%.440s/%.64s", cache_dir, de->d_name);
		unlink(full);
	}
	closedir(d);
	cache_trim_heap();
}
