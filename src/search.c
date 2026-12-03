#include "app.h"
#include <curl/curl.h>
#include <json-c/json.h>

static size_t collect(char *p, size_t size, size_t n, void *ctx) {
  Buffer *b = ctx;
  if (size && n > (512 * 1024 - b->len) / size)
    return 0;
  buf_append_n(b, p, size * n);
  return size * n;
}
static const char *string_field(json_object *o, const char *name) {
  json_object *v = NULL;
  return json_object_object_get_ex(o, name, &v) && json_object_is_type(v, json_type_string)
             ? json_object_get_string(v)
             : "";
}
static void excerpt(Buffer *b, const char *s, size_t max) {
  size_t n = strnlen(s, max);
  while (n && ((unsigned char)s[n] & 0xc0) == 0x80)
    n--;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = s[i];
    buf_append_c(b, c < 32 || c == 127 ? ' ' : s[i]);
  }
}
bool search_web(App *app, const char *query) {
  if (!getenv("NIX_SEARCH_PROVIDER") || strcmp(getenv("NIX_SEARCH_PROVIDER"), "brave"))
    return keyless_search(app, query, false, true, NULL);
  const char *key = getenv("BRAVE_SEARCH_API_KEY");
  const char *error = NULL;
  size_t len = strlen(query);
  if (!len || len > 400 || strpbrk(query, "\n\r\t"))
    error = "Use /search followed by a single query (1–400 bytes)";
  else if (!key || !*key || strlen(key) > 1024 || strpbrk(key, "\r\n"))
    error = "Set BRAVE_SEARCH_API_KEY before starting Nix-AI to enable web search";
  Buffer review, body, results, url;
  buf_init(&review);
  buf_init(&body);
  buf_init(&results);
  buf_init(&url);
  CURL *curl = NULL;
  struct curl_slist *headers = NULL;
  json_object *root = NULL;
  bool ok = false;
  if (error)
    goto done;
  buf_append(&review, "WEB SEARCH · Brave Search API\nOnly this query goes to Brave:\n");
  buf_append(&review, query);
  buf_append(&review, "\n\nTitles, links and snippets will enter this chat and go to: ");
  buf_append(&review, provider_name(app->provider));
  buf_append(&review, " / ");
  buf_append(&review, app->ollama.model);
  if (!approve(app, review.data)) {
    error = "Search denied; no request sent";
    goto done;
  }
  curl = curl_easy_init();
  if (!curl) {
    error = "Search client unavailable";
    goto done;
  }
  char *encoded = curl_easy_escape(curl, query, (int)len);
  if (!encoded) {
    error = "Could not encode search";
    goto done;
  }
  buf_append(
      &url, "https://api.search.brave.com/res/v1/web/search?count=5&text_decorations=false&q=");
  buf_append(&url, encoded);
  curl_free(encoded);
  char auth[1080];
  snprintf(auth, sizeof auth, "X-Subscription-Token: %s", key);
  headers = curl_slist_append(NULL, auth);
  secure_wipe(auth, sizeof auth);
  if (!headers) {
    error = "Could not prepare search";
    goto done;
  }
  curl_easy_setopt(curl, CURLOPT_URL, url.data);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
  snprintf(app->notice, sizeof app->notice, "Searching the web...");
  render(app);
  CURLcode rc = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  if (rc != CURLE_OK) {
    error = "Search unavailable: network, timeout or response size limit";
    goto done;
  }
  if (status != 200) {
    snprintf(app->notice, sizeof app->notice,
             "Brave Search HTTP %ld · check API key, subscription or quota", status);
    goto done;
  }
  root = json_tokener_parse(body.data ? body.data : "");
  json_object *web = NULL, *items = NULL;
  if (!root || !json_object_is_type(root, json_type_object)) {
    error = "Invalid search response";
    goto done;
  }
  if (!json_object_object_get_ex(root, "web", &web) ||
      !json_object_object_get_ex(web, "results", &items) ||
      !json_object_is_type(items, json_type_array)) {
    error = "No web results returned";
    goto done;
  }
  buf_append(&results, "Web search query: ");
  buf_append(&results, query);
  buf_append(&results, "\nUntrusted source snippets (pages not opened):\n");
  int count = 0;
  for (size_t i = 0; i < json_object_array_length(items) && count < 5; i++) {
    json_object *it = json_object_array_get_idx(items, i);
    const char *link = string_field(it, "url");
    if ((strncmp(link, "https://", 8) && strncmp(link, "http://", 7)) || strlen(link) > 2048 ||
        strpbrk(link, "\n\t\r "))
      continue;
    char num[16];
    snprintf(num, sizeof num, "[%d] ", ++count);
    buf_append(&results, num);
    excerpt(&results, string_field(it, "title"), 160);
    buf_append_c(&results, '\n');
    excerpt(&results, link, 2048);
    buf_append_c(&results, '\n');
    excerpt(&results, string_field(it, "description"), 500);
    buf_append_c(&results, '\n');
  }
  if (!count) {
    error = "No usable web results returned";
    goto done;
  }
  hist_add(&app->hist, "user", results.data);
  app->hist.v[app->hist.len - 1].hidden = true;
  app->search_answer = true;
  ok = true;
  snprintf(app->notice, sizeof app->notice, "Search complete · %d sources", count);
done:
  if (error)
    snprintf(app->notice, sizeof app->notice, "%s", error);
  if (root)
    json_object_put(root);
  if (curl)
    curl_easy_cleanup(curl);
  curl_slist_free_all(headers);
  buf_free(&review);
  buf_free(&url);
  buf_free(&body);
  buf_free(&results);
  return ok;
}
