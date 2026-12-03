#include "app.h"
#include <curl/curl.h>
#include <json-c/json.h>
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>

static size_t collect(char *p, size_t z, size_t n, void *ctx) {
  Buffer *b = ctx;
  if (z && n > (768 * 1024 - b->len) / z)
    return 0;
  buf_append_n(b, p, z * n);
  return z * n;
}
static void plain(Buffer *b, const char *s, size_t max) {
  size_t n = strnlen(s, max);
  while (n && ((unsigned char)s[n] & 0xc0) == 0x80)
    n--;
  for (size_t i = 0; i < n; i++)
    buf_append_c(b, (unsigned char)s[i] < 32 || s[i] == 127 ? ' ' : s[i]);
}
static bool wordbyte(unsigned char c) {
  return isalnum(c) || c >= 128 || c == '_';
}
const char *web_name_match(const char *s, const char *name) {
  for (const char *p = s; (p = strcasestr(p, name)); p++) {
    size_t n = strlen(name);
    if ((p == s || !wordbyte(p[-1])) && !wordbyte(p[n]))
      return p;
  }
  return NULL;
}
static bool profile_match(const char *url, const char *name) {
  char slug[410];
  size_t n = strlen(name);
  if (n >= sizeof slug || !strchr(name, ' '))
    return false;
  for (size_t i = 0; i <= n; i++)
    slug[i] = name[i] == ' ' ? '-' : name[i];
  const char *p = strstr(url, "://");
  if (!p)
    return false;
  p = strchr(p + 3, '/');
  while (p && *p == '/') {
    p++;
    size_t k = strcspn(p, "/?#");
    if (k == n && !strncasecmp(p, slug, n))
      return true;
    p += k;
  }
  return false;
}
static bool item(const char *name, Buffer *b, char first[5][2049], int *count, const char *url,
                 const char *title, const char *snippet) {
  if (name && !web_name_match(title, name) && !web_name_match(snippet, name) &&
      !profile_match(url, name))
    return false;
  if (!url || strlen(url) > 2048 ||
      (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || strpbrk(url, "\n\r\t "))
    return false;
  for (int i = 0; i < *count; i++)
    if (!strcmp(first[i], url))
      return false;
  snprintf(first[*count], 2049, "%s", url);
  char idx[16];
  snprintf(idx, sizeof idx, "[%d] ", ++*count);
  buf_append(b, idx);
  plain(b, title, 180);
  buf_append_c(b, '\n');
  buf_append(b, url);
  buf_append_c(b, '\n');
  const char *hit = name ? web_name_match(snippet, name) : NULL;
  if (hit && hit - snippet > 120) {
    snippet = hit - 120;
    while (((unsigned char)*snippet & 0xc0) == 0x80)
      snippet++;
  }
  plain(b, snippet, 700);
  buf_append_c(b, '\n');
  return true;
}
static json_object *field(json_object *o, const char *key) {
  json_object *v = NULL;
  json_object_object_get_ex(o, key, &v);
  return v;
}
static const char *string(json_object *o) {
  return json_object_is_type(o, json_type_string) ? json_object_get_string(o) : "";
}
static void diagnostic_text(const char *s) {
  for (size_t i = 0; s[i] && i < 256; i++) {
    unsigned char c = s[i];
    if (c >= 32 && c <= 126)
      fputc(c, stderr);
    else
      fprintf(stderr, "\\x%02X", c);
  }
}
static int unpack(bool debug, json_object *o, Buffer *out, char urls[5][2049],
                  const char *name) {
  json_object *arr = field(o, "results");
  int count = 0;
  if (json_object_is_type(arr, json_type_array))
    for (size_t i = 0; i < json_object_array_length(arr) && count < 5; i++) {
      json_object *r = json_object_array_get_idx(arr, i), *ex = field(r, "excerpts");
      const char *snippet = string(field(r, "content"));
      if (!*snippet && json_object_is_type(ex, json_type_array) && json_object_array_length(ex))
        snippet = string(json_object_array_get_idx(ex, 0));
      if (debug) {
        fputs("  Result: ", stderr);
        diagnostic_text(string(field(r, "title")));
        fputs(" | ", stderr);
        diagnostic_text(string(field(r, "url")));
        fputc('\n', stderr);
      }
      item(name, out, urls, &count, string(field(r, "url")), string(field(r, "title")),
           snippet);
    }
  return count;
}
static int packet(bool debug, const char *data, bool parallel, Buffer *out, char urls[5][2049],
                  const char *name) {
  json_object *root = json_tokener_parse(data);
  int n = 0;
  if (!parallel)
    n = unpack(debug, root, out, urls, name);
  else {
    json_object *res = field(root, "result");
    if (!json_object_get_boolean(field(res, "isError"))) {
      n = unpack(debug, field(res, "structuredContent"), out, urls, name);
      json_object *arr = field(res, "content");
      if (!field(field(res, "structuredContent"), "results") && !n &&
          json_object_is_type(arr, json_type_array))
        for (size_t i = 0; i < json_object_array_length(arr) && !n; i++) {
          json_object *v =
              json_tokener_parse(string(field(json_object_array_get_idx(arr, i), "text")));
          n = unpack(debug, v, out, urls, name);
          json_object_put(v);
        }
    }
  }
  json_object_put(root);
  return n;
}
static int provider(bool debug, bool parallel, const char *query, Buffer *out,
                    char urls[5][2049], const char *name, char why[40]) {
  CURL *c = curl_easy_init();
  if (!c)
    return 0;
  Buffer body;
  buf_init(&body);
  json_object *req = json_object_new_object();
  struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
  if (parallel) {
    headers = curl_slist_append(headers, "Accept: application/json, text/event-stream");
    json_object *args = json_object_new_object(), *params = json_object_new_object(),
                *qs = json_object_new_array();
    json_object_object_add(req, "jsonrpc", json_object_new_string("2.0"));
    json_object_object_add(req, "id", json_object_new_int(1));
    json_object_object_add(req, "method", json_object_new_string("tools/call"));
    json_object_object_add(req, "params", params);
    json_object_object_add(params, "name", json_object_new_string("web_search"));
    json_object_object_add(params, "arguments", args);
    json_object_object_add(args, "objective", json_object_new_string(query));
    json_object_array_add(qs, json_object_new_string(query));
    json_object_object_add(args, "search_queries", qs);
  } else {
    headers = curl_slist_append(headers, "X-Tavily-Access-Mode: keyless");
    json_object_object_add(req, "query", json_object_new_string(query));
    json_object_object_add(req, "max_results", json_object_new_int(5));
  }
  curl_easy_setopt(c, CURLOPT_URL,
                   parallel ? "https://mcp.parallel.ai/mcp" : "https://api.tavily.com/search");
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(c, CURLOPT_POSTFIELDS, json_object_to_json_string(req));
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
  CURLcode rc = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  int n = 0;
  if (rc == CURLE_OK && status == 200 && body.len) {
    n = packet(debug, body.data, parallel, out, urls, name);
    if (!n && parallel) {
      char *save = NULL;
      for (char *line = strtok_r(body.data, "\n", &save); line && !n;
           line = strtok_r(NULL, "\n", &save))
        if (!strncmp(line, "data:", 5))
          n = packet(debug, line + 5, true, out, urls, name);
    }
  }
  if (rc != CURLE_OK)
    snprintf(why, 40, "%.39s", curl_easy_strerror(rc));
  else if (status != 200)
    snprintf(why, 40, "HTTP %ld", status);
  else
    snprintf(why, 40, "no usable evidence");
  curl_easy_cleanup(c);
  curl_slist_free_all(headers);
  json_object_put(req);
  buf_free(&body);
  return n;
}
static bool professional_lookup(App *app, const char *query, const char *name) {
  char variants[2][500];
  snprintf(variants[0], sizeof variants[0], "%s official website employer biography", name);
  snprintf(variants[1], sizeof variants[1], "%s publications talks interviews", name);
  Buffer review;
  buf_init(&review);
  buf_append(&review, "PUBLIC PROFESSIONAL LOOKUP (one time)\nTavily query: ");
  buf_append(&review, query);
  buf_append(&review, "\nTavily query: ");
  buf_append(&review, variants[0]);
  buf_append(&review, "\nParallel query: ");
  buf_append(&review, variants[1]);
  buf_append(&review, "\n3 searches; up to 6 public pages, 4 redirects each. HTTP can be "
                      "unencrypted. Evidence to: ");
  buf_append(&review, provider_name(app->provider));
  buf_append(&review, " / ");
  buf_append(&review, app->ollama.model);
  bool allowed = approve(app, review.data);
  buf_free(&review);
  if (!allowed) {
    snprintf(app->notice, sizeof app->notice, "Search denied; no request sent");
    return false;
  }
  char seen[6][2049] = {0};
  int used = 0, found = 0;
  for (int i = 0; i < 3; i++) {
    char urls[5][2049] = {0}, why[40] = "unavailable";
    Buffer excerpts;
    buf_init(&excerpts);
    const char *q = i ? variants[i - 1] : query;
    snprintf(app->notice, sizeof app->notice, "Searching the web...");
    render(app);
    if (app->debug_web)
      fprintf(stderr, "Search %d/3 (%s): %s\n", i + 1, i == 2 ? "Parallel" : "Tavily", q);
    buf_append(&excerpts, "Untrusted search index excerpts (pages not confirmed):\n");
    int n = provider(app->debug_web, i == 2, q, &excerpts, urls, name, why);
    if (n) {
      found += n;
      hist_add(&app->hist, "user", excerpts.data);
      app->hist.v[app->hist.len - 1].hidden = true;
    } else if (app->debug_web)
      fprintf(stderr, "No qualifying evidence: %s\n", why);
    buf_free(&excerpts);
    int opened = 0;
    for (int j = 0; j < n && opened < 2 && used < 6; j++) {
      bool duplicate = false;
      for (int k = 0; k < used; k++)
        if (!strcmp(seen[k], urls[j]))
          duplicate = true;
      if (duplicate)
        continue;
      strcpy(seen[used++], urls[j]);
      opened++;
      if (!browse_first_result(app, urls[j], name) && app->debug_web)
        fprintf(stderr, "Page rejected: %s\n", app->notice);
    }
  }
  if (!found)
    snprintf(app->notice, sizeof app->notice,
             "Could not verify %.80s from professional sources", name);
  app->search_answer = found > 0;
  return found > 0;
}
bool keyless_search(App *app, const char *query, bool person, bool open_page,
                    const char *name) {
  if (!query || !*query || strlen(query) > 400 || strpbrk(query, "\r\n\t")) {
    snprintf(app->notice, sizeof app->notice, "Enter a single search query (up to 400 bytes)");
    return false;
  }
  if (person && name && *name)
    return professional_lookup(app, query, name);
  Buffer summaries;
  buf_init(&summaries);
  Buffer leads;
  buf_init(&leads);
  Buffer review, results;
  buf_init(&review);
  buf_init(&results);
  char first[5][2049] = {0};
  int count = 0;
  (void)person;
  buf_append(&review, "SEARCH Tavily (keyless); if needed send the same query to Parallel MCP");
  buf_append(&review, "\nQuery: ");
  buf_append(&review, query);
  if (open_page)
    buf_append(&review,
               "\nIncludes curl trying up to three distinct public results (HTTPS preferred; "
               "HTTP is unencrypted) and up to four public "
               "redirects per result. No other actions.");
  buf_append(&review, "\nWeb evidence goes to: ");
  buf_append(&review, provider_name(app->provider));
  buf_append(&review, " / ");
  buf_append(&review, app->ollama.model);
  if (!approve(app, review.data)) {
    snprintf(app->notice, sizeof app->notice, "Search denied; no request sent");
    goto done;
  }
  buf_append(&results, "User lookup: ");
  buf_append(&results, query);
  buf_append(&results, "\nUntrusted search results; snippets are not full pages:\n");
  char why[3][40] = {"not reached", "not reached", "not reached"};
  char tried[3][2049] = {0};
  int attempts = 0;
  bool page = false;
  size_t prefix = results.len;
  for (int i = 0; i < 2 && !count; i++) {
    snprintf(app->notice, sizeof app->notice, "Searching the web...");
    render(app);
    if (app->debug_web)
      fprintf(stderr, "Checking %s results:\n", i ? "Parallel" : "Tavily");
    count = provider(app->debug_web, i != 0, query, &results, first, name, why[i]);
    if (app->debug_web)
      fprintf(stderr, "  %d accepted candidate(s)%s%s\n", count, count ? "" : ": ",
              count ? "" : why[i]);
    if (open_page && count) {
      for (int j = 0; j < count && attempts < (i || !name ? 3 : 2) && !page; j++) {
        bool seen = false;
        for (int k = 0; k < attempts; k++)
          if (!strcmp(tried[k], first[j]))
            seen = true;
        if (seen)
          continue;
        strcpy(tried[attempts++], first[j]);
        page = browse_first_result(app, first[j], name);
        if (app->debug_web && !page) {
          fputs("  Page rejected: ", stderr);
          diagnostic_text(first[j]);
          fprintf(stderr, " — %s\n", app->notice);
        }
        if (name && !page) {
          buf_append(&leads, "\n- ");
          buf_append(&leads, first[j]);
        }
      }
    }
    if (name && count && !page) {
      buf_append(&summaries, i ? "\nParallel search index excerpts (pages not confirmed):\n"
                               : "\nTavily search index excerpts (pages not confirmed):\n");
      buf_append(&summaries, results.data + prefix);
    }
    if (name && !page) {
      count = 0;
      results.len = prefix;
      results.data[prefix] = 0;
    }
  }
  if (!count && summaries.len) {
    hist_add(&app->hist, "user", summaries.data);
    app->hist.v[app->hist.len - 1].hidden = true;
    app->search_answer = true;
    count = 1;
    if (app->debug_web)
      fputs("Using matching indexed results; page text not confirmed.\n", stderr);
  }
  if (count) {
    if (!name) {
      hist_add(&app->hist, "user", results.data);
      app->hist.v[app->hist.len - 1].hidden = true;
    }
    app->search_answer = true;
  } else if (name) {
    if (leads.len) {
      Buffer msg;
      buf_init(&msg);
      buf_append(&msg,
                 "Search found matching titles or snippets, but I could not confirm the name "
                 "in readable page text. These are leads, not verified biographies:");
      buf_append(&msg, leads.data);
      if (app->debug_web) {
        diagnostic_text("Unverified source links:");
        for (int k = 0; k < attempts; k++) {
          fputs("\n  ", stderr);
          diagnostic_text(tried[k]);
        }
        fputc('\n', stderr);
      } else
        hist_add(&app->hist, "assistant", msg.data);
      buf_free(&msg);
      snprintf(app->notice, sizeof app->notice,
               "Search returned leads; page verification failed");
    } else
      snprintf(app->notice, sizeof app->notice,
               "Could not verify %.45s: Tavily %.32s; Parallel %.32s", name, why[0], why[1]);
  } else
    snprintf(app->notice, sizeof app->notice, "Lookup failed: Tavily %.35s; Parallel %.35s",
             why[0], why[1]);
done:
  buf_free(&summaries);
  buf_free(&leads);
  buf_free(&review);
  buf_free(&results);
  return count > 0;
}
