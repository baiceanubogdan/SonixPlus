#include "ytm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "src/system/core/config.h"
#include "src/system/core/json.h"
#include "src/system/net/http.h"

#define YTM_CFG_SECTION "ytm"
#define YTM_API_TIMEOUT 12
#define YTM_API_LIMIT (64 * 1024) // Hard 64 KB cap for 64 MB RAM HiBy R1

static inline void ytm_trim_heap(void) {
#ifdef __GLIBC__
	malloc_trim(0);
#endif
}

static char cfg_bridge_url[YTM_URL_MAX];
static char cfg_saved_url[YTM_URL_MAX];
static char cfg_token[192];
static int cfg_quality = YTM_QUALITY_M4A;

static __thread char last_error[160];

static void set_error(const char *msg) {
	if (!msg || !msg[0]) {
		last_error[0] = '\0';
		return;
	}
	snprintf(last_error, sizeof(last_error), "%s", msg);
}

const char *ytm_last_error(void) { return last_error; }

bool ytm_valid_id(const char *id) {
	if (!id) {
		return false;
	}
	size_t n = strlen(id);
	if (n < 6 || n >= YTM_ID_MAX) {
		return false;
	}
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)id[i];
		bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) {
			return false;
		}
	}
	return true;
}

static void normalize_base_url(const char *in, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	out[0] = '\0';
	if (!in || !in[0]) {
		return;
	}
	while (*in == ' ' || *in == '\t') {
		in++;
	}
	if (!*in) {
		return;
	}
	char tmp[YTM_URL_MAX];
	bool has_scheme = (strncmp(in, "http://", 7) == 0 || strncmp(in, "https://", 8) == 0);
	if (!has_scheme) {
		snprintf(tmp, sizeof(tmp), "http://%s", in);
	} else {
		snprintf(tmp, sizeof(tmp), "%s", in);
	}
	size_t n = strlen(tmp);
	while (n > 0 && (tmp[n - 1] == '/' || tmp[n - 1] == ' ' || tmp[n - 1] == '\t')) {
		tmp[--n] = '\0';
	}
	// If the user typed just an IP/host without scheme or port (e.g. "192.168.1.138"),
	// append the default bridge port :8765 automatically!
	const char *after_scheme = strstr(tmp, "://");
	after_scheme = after_scheme ? after_scheme + 3 : tmp;
	if (!has_scheme && strchr(after_scheme, ':') == NULL && strchr(after_scheme, '/') == NULL) {
		snprintf(out, size, "%.500s:8765", tmp);
	} else {
		snprintf(out, size, "%s", tmp);
	}
}

void ytm_format_short_host(const char *full_url, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	out[0] = '\0';
	if (!full_url || !full_url[0]) {
		return;
	}
	const char *p = full_url;
	if (strncmp(p, "http://", 7) == 0) {
		p += 7;
	}
	snprintf(out, size, "%s", p);
	size_t n = strlen(out);
	if (strncmp(full_url, "http://", 7) == 0 && n > 5 && strcmp(out + n - 5, ":8765") == 0) {
		out[n - 5] = '\0';
	}
}

void ytm_init(void) {
	normalize_base_url(config_get(YTM_CFG_SECTION, "bridge_url", ""), cfg_bridge_url, sizeof(cfg_bridge_url));
	normalize_base_url(config_get(YTM_CFG_SECTION, "saved_url", ""), cfg_saved_url, sizeof(cfg_saved_url));
	snprintf(cfg_token, sizeof(cfg_token), "%s", config_get(YTM_CFG_SECTION, "token", ""));
	int q = (int)config_get_int(YTM_CFG_SECTION, "quality", YTM_QUALITY_M4A);
	cfg_quality = (q == YTM_QUALITY_OPUS) ? YTM_QUALITY_OPUS : YTM_QUALITY_M4A;
}

bool ytm_configured(void) { return cfg_bridge_url[0] != '\0'; }
const char *ytm_get_bridge_url(void) { return cfg_bridge_url; }

void ytm_set_bridge_url(const char *url) {
	normalize_base_url(url, cfg_bridge_url, sizeof(cfg_bridge_url));
	config_set(YTM_CFG_SECTION, "bridge_url", cfg_bridge_url);
	config_save();
}

const char *ytm_get_saved_url(void) { return cfg_saved_url; }

void ytm_set_saved_url(const char *url) {
	normalize_base_url(url, cfg_saved_url, sizeof(cfg_saved_url));
	config_set(YTM_CFG_SECTION, "saved_url", cfg_saved_url);
	config_save();
}

const char *ytm_get_token(void) { return cfg_token; }

void ytm_set_token(const char *token) {
	snprintf(cfg_token, sizeof(cfg_token), "%s", token ? token : "");
	config_set(YTM_CFG_SECTION, "token", cfg_token);
	config_save();
}

int ytm_get_quality(void) { return cfg_quality; }

void ytm_set_quality(int quality) {
	cfg_quality = (quality == YTM_QUALITY_OPUS) ? YTM_QUALITY_OPUS : YTM_QUALITY_M4A;
	config_set_int(YTM_CFG_SECTION, "quality", cfg_quality);
	config_save();
}

const char *ytm_quality_label(int quality) {
	return (quality == YTM_QUALITY_OPUS) ? "Opus ~160 (Ogg)" : "AAC 128 (M4A)";
}

const char *ytm_expected_ext(int quality) { return (quality == YTM_QUALITY_OPUS) ? "ogg" : "m4a"; }

static void build_headers(char *out, size_t size) {
	if (cfg_token[0]) {
		snprintf(out, size,
				 "Accept: application/json\r\n"
				 "Authorization: Bearer %s\r\n",
				 cfg_token);
	} else {
		snprintf(out, size, "Accept: application/json\r\n");
	}
}

static bool bridge_get_json(const char *path_and_query, char **body_out, int *status_out) {
	set_error("");
	if (!ytm_configured()) {
		set_error("Set bridge URL first");
		return false;
	}
	char url[YTM_URL_MAX + 768];
	snprintf(url, sizeof(url), "%s%s", cfg_bridge_url, path_and_query);

	char headers[320];
	build_headers(headers, sizeof(headers));

	http_req_t req;
	memset(&req, 0, sizeof(req));
	req.method = "GET";
	req.extra_headers = headers;
	req.want_error_body = true;
	req.http11 = true;

	size_t len = 0;
	int status = 0;
	bool ok = http_request(url, &req, body_out, &len, YTM_API_LIMIT, YTM_API_TIMEOUT, &status);
	if (status_out) {
		*status_out = status;
	}
	if (!ok || status < 200 || status >= 300) {
		if (status == 401) {
			if (*body_out && (strstr(*body_out, "session expired") || strstr(*body_out, "Sign in") ||
							  strstr(*body_out, "browser.json"))) {
				set_error("YTM session expired (refresh auth)");
			} else {
				set_error("Unauthorized (check token)");
			}
		} else if (status > 0) {
			char msg[96];
			if (status == 400 && *body_out && strstr(*body_out, "Live streams")) {
				snprintf(msg, sizeof(msg), "Live stream not supported");
			} else {
				snprintf(msg, sizeof(msg), "Bridge HTTP %d", status);
			}
			set_error(msg);
		} else {
			const char *he = http_last_error();
			set_error(he && he[0] ? he : "Cannot reach bridge");
		}
		if (*body_out) {
			free(*body_out);
			*body_out = NULL;
			ytm_trim_heap();
		}
		return false;
	}
	return true;
}

static void parse_track_obj(const json_doc_t *doc, int obj, ytm_track_t *t) {
	memset(t, 0, sizeof(*t));
	json_obj_str(doc, obj, "id", t->id, sizeof(t->id));
	json_obj_str(doc, obj, "title", t->title, sizeof(t->title));
	json_obj_str(doc, obj, "artist", t->artist, sizeof(t->artist));
	json_obj_str(doc, obj, "album", t->album, sizeof(t->album));
	t->duration = (int)json_obj_long(doc, obj, "duration", 0);
	t->liked = json_obj_bool(doc, obj, "liked", false);
	if (!t->title[0]) {
		snprintf(t->title, sizeof(t->title), "Unknown Track");
	}
}

static int parse_track_array(const char *json_text, ytm_track_t *out, int max, bool *more_out) {
	if (more_out) {
		*more_out = false;
	}
	if (!json_text || !out || max <= 0) {
		return 0;
	}
	json_doc_t doc;
	if (!json_parse(json_text, &doc)) {
		set_error("Invalid JSON from bridge");
		return -1;
	}
	int root = json_root(&doc);
	if (more_out) {
		*more_out = json_obj_bool(&doc, root, "more", false);
	}
	int arr = json_get(&doc, root, "items");
	int n = json_len(&doc, arr);
	int written = 0;
	for (int i = 0; i < n && written < max; i++) {
		int item = json_at(&doc, arr, i);
		ytm_track_t tmp;
		parse_track_obj(&doc, item, &tmp);
		if (ytm_valid_id(tmp.id)) {
			out[written++] = tmp;
		}
	}
	json_free(&doc);
	return written;
}

bool ytm_check_health(ytm_health_t *out) {
	if (out) {
		memset(out, 0, sizeof(*out));
	}
	char *body = NULL;
	if (!bridge_get_json("/health", &body, NULL)) {
		return false;
	}
	json_doc_t doc;
	bool ok = false;
	if (json_parse(body, &doc)) {
		int root = json_root(&doc);
		ok = json_obj_bool(&doc, root, "ok", false);
		if (out) {
			out->ok = ok;
			out->auth = json_obj_bool(&doc, root, "auth", false);
			out->mock = json_obj_bool(&doc, root, "mock", false);
			out->ffmpeg = json_obj_bool(&doc, root, "ffmpeg", false);
			out->token_required = json_obj_bool(&doc, root, "token_required", false);
			json_obj_str(&doc, root, "version", out->version, sizeof(out->version));
			json_obj_str(&doc, root, "ytdlp", out->ytdlp, sizeof(out->ytdlp));
		}
		json_free(&doc);
	} else {
		set_error("Invalid /health response");
	}
	free(body);
	return ok;
}

bool ytm_get_home(ytm_track_t *out, int max, int *count) {
	if (count) {
		*count = 0;
	}
	char path[64];
	snprintf(path, sizeof(path), "/home?limit=%d", max > 0 ? max : 20);
	char *body = NULL;
	if (!bridge_get_json(path, &body, NULL)) {
		return false;
	}
	int n = parse_track_array(body, out, max, NULL);
	free(body);
	ytm_trim_heap();
	if (n < 0) {
		return false;
	}
	if (count) {
		*count = n;
	}
	return true;
}

bool ytm_get_playlists(ytm_playlist_t *out, int max, int *count) {
	if (count) {
		*count = 0;
	}
	char *body = NULL;
	if (!bridge_get_json("/playlists", &body, NULL)) {
		return false;
	}
	json_doc_t doc;
	if (!json_parse(body, &doc)) {
		free(body);
		ytm_trim_heap();
		set_error("Invalid JSON from bridge");
		return false;
	}
	int root = json_root(&doc);
	int arr = json_get(&doc, root, "items");
	int n = json_len(&doc, arr);
	int written = 0;
	for (int i = 0; i < n && written < max; i++) {
		int item = json_at(&doc, arr, i);
		ytm_playlist_t p;
		memset(&p, 0, sizeof(p));
		json_obj_str(&doc, item, "id", p.id, sizeof(p.id));
		json_obj_str(&doc, item, "title", p.title, sizeof(p.title));
		json_obj_str(&doc, item, "subtitle", p.subtitle, sizeof(p.subtitle));
		p.count = (int)json_obj_long(&doc, item, "count", 0);
		if (p.id[0]) {
			out[written++] = p;
		}
	}
	json_free(&doc);
	free(body);
	ytm_trim_heap();
	if (count) {
		*count = written;
	}
	return true;
}

bool ytm_get_playlist_tracks(const char *playlist_id, int offset, int limit, ytm_track_t *out, int max, int *count,
							 bool *more) {
	if (count) {
		*count = 0;
	}
	char enc[192];
	http_url_encode(playlist_id ? playlist_id : "LM", enc, sizeof(enc));
	char path[256];
	snprintf(path, sizeof(path), "/playlist?id=%s&offset=%d&limit=%d", enc, offset, limit);
	char *body = NULL;
	if (!bridge_get_json(path, &body, NULL)) {
		return false;
	}
	int n = parse_track_array(body, out, max, more);
	free(body);
	if (n < 0) {
		return false;
	}
	if (count) {
		*count = n;
	}
	return true;
}

bool ytm_get_radio_filtered(const char *video_id, int limit, const char *exclude_csv, ytm_track_t *out, int max,
							int *count) {
	if (count) {
		*count = 0;
	}
	if (!ytm_valid_id(video_id)) {
		set_error("Invalid video id");
		return false;
	}
	char path[704];
	if (exclude_csv && exclude_csv[0]) {
		char enc[512];
		http_url_encode(exclude_csv, enc, sizeof(enc));
		snprintf(path, sizeof(path), "/radio?id=%s&limit=%d&exclude=%.480s", video_id, limit > 0 ? limit : 25, enc);
	} else {
		snprintf(path, sizeof(path), "/radio?id=%s&limit=%d", video_id, limit > 0 ? limit : 25);
	}
	char *body = NULL;
	if (!bridge_get_json(path, &body, NULL)) {
		return false;
	}
	int n = parse_track_array(body, out, max, NULL);
	free(body);
	ytm_trim_heap();
	if (n < 0) {
		return false;
	}
	if (count) {
		*count = n;
	}
	return true;
}

bool ytm_get_radio(const char *video_id, int limit, ytm_track_t *out, int max, int *count) {
	return ytm_get_radio_filtered(video_id, limit, NULL, out, max, count);
}

bool ytm_search_songs(const char *query, int limit, ytm_track_t *out, int max, int *count) {
	if (count) {
		*count = 0;
	}
	if (!query || !query[0]) {
		return true;
	}
	char enc[256];
	http_url_encode(query, enc, sizeof(enc));
	char path[320];
	snprintf(path, sizeof(path), "/search?q=%s&type=songs&limit=%d", enc, limit > 0 ? limit : 20);
	char *body = NULL;
	if (!bridge_get_json(path, &body, NULL)) {
		return false;
	}
	int n = parse_track_array(body, out, max, NULL);
	free(body);
	ytm_trim_heap();
	if (n < 0) {
		return false;
	}
	if (count) {
		*count = n;
	}
	return true;
}

bool ytm_set_like(const char *video_id, bool like) {
	set_error("");
	if (!ytm_configured() || !ytm_valid_id(video_id)) {
		set_error("Invalid request");
		return false;
	}
	char url[YTM_URL_MAX + 32];
	snprintf(url, sizeof(url), "%s/rate", cfg_bridge_url);

	char headers[320];
	build_headers(headers, sizeof(headers));

	char payload[96];
	snprintf(payload, sizeof(payload), "{\"id\":\"%s\",\"like\":%s}", video_id, like ? "true" : "false");

	http_req_t req;
	memset(&req, 0, sizeof(req));
	req.method = "POST";
	req.extra_headers = headers;
	req.body = payload;
	req.content_type = "application/json";
	req.want_error_body = true;
	req.http11 = true;

	char *body = NULL;
	size_t len = 0;
	int status = 0;
	bool ok = http_request(url, &req, &body, &len, 4096, YTM_API_TIMEOUT, &status);
	free(body);
	if (!ok || status < 200 || status >= 300) {
		if (status == 401) {
			set_error("Auth required to like");
		} else if (status > 0) {
			char msg[96];
			snprintf(msg, sizeof(msg), "Like failed (HTTP %d)", status);
			set_error(msg);
		} else {
			const char *he = http_last_error();
			set_error(he && he[0] ? he : "Could not reach bridge");
		}
		return false;
	}
	return true;
}

void ytm_stream_url(const char *video_id, int quality, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	out[0] = '\0';
	if (!ytm_configured() || !ytm_valid_id(video_id)) {
		return;
	}
	const char *fmt = (quality == YTM_QUALITY_OPUS) ? "opus" : "m4a";
	if (cfg_token[0]) {
		char enc[256];
		http_url_encode(cfg_token, enc, sizeof(enc));
		snprintf(out, size, "%s/stream/%s?fmt=%s&token=%s", cfg_bridge_url, video_id, fmt, enc);
	} else {
		snprintf(out, size, "%s/stream/%s?fmt=%s", cfg_bridge_url, video_id, fmt);
	}
}

void ytm_thumb_url(const char *video_id, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	out[0] = '\0';
	if (!ytm_configured() || !ytm_valid_id(video_id)) {
		return;
	}
	if (cfg_token[0]) {
		char enc[256];
		http_url_encode(cfg_token, enc, sizeof(enc));
		snprintf(out, size, "%s/thumb/%s?px=240&token=%s", cfg_bridge_url, video_id, enc);
	} else {
		snprintf(out, size, "%s/thumb/%s?px=240", cfg_bridge_url, video_id);
	}
}
