#include "app.h"
#include <curl/curl.h>
#include <json-c/json.h>
#include <poll.h>

typedef struct {
  const char *name, *env, *url;
} Host;
static const Host hosts[] = {
    {"ollama", NULL, NULL},
    {"openai", "OPENAI_API_KEY", "https://api.openai.com/v1/chat/completions"},
    {"anthropic", "ANTHROPIC_API_KEY", "https://api.anthropic.com/v1/messages"},
    {"deepseek", "DEEPSEEK_API_KEY", "https://api.deepseek.com/chat/completions"},
    {"oneprovider", "ONEPROVIDER_API_KEY", "https://api.oneprovider.dev/v1/chat/completions"}};
static char keys[5][1024];
const char *provider_name(int i) {
  return hosts[i].name;
}
static int provider_id(const char *s) {
  for (int i = 0; i < 5; i++)
    if (!strcmp(s, hosts[i].name))
      return i;
  return !strcmp(s, "claude") ? 2 : -1;
}
void cloud_cleanup(void) {
  secure_wipe(keys, sizeof keys);
  vault_lock();
}

void cloud_key(App *app, const char *arg) {
  int i = provider_id(arg);
  const char *msg =
      i > 0 ? vault_open(keys, true) : "Use /key openai|anthropic|deepseek|oneprovider";
  if (!msg) {
    char prompt[96], tmp[1024] = {0};
    snprintf(prompt, sizeof prompt, "%s API key", hosts[i].name);
    if (hidden_input(prompt, tmp, sizeof tmp)) {
      char previous[1024];
      memcpy(previous, keys[i], sizeof previous);
      memcpy(keys[i], tmp, sizeof tmp);
      if (vault_save(keys))
        msg = "Key stored in encrypted vault";
      else {
        memcpy(keys[i], previous, sizeof previous);
        msg = "Vault save failed; key not changed in memory";
      }
      secure_wipe(previous, sizeof previous);
    } else
      msg = "Key entry cancelled";
    secure_wipe(tmp, sizeof tmp);
  }
  snprintf(app->notice, sizeof app->notice, "%s", msg);
}

bool cloud_select(App *app, const char *arg) {
  char name[24], model[128], extra;
  if (!strcmp(arg, "ollama")) {
    app->provider = 0;
    snprintf(app->ollama.model, sizeof app->ollama.model, "%s",
             selected_model[0] ? selected_model : DEFAULT_MODEL);
    return true;
  }
  if (sscanf(arg, "%23s %127s %c", name, model, &extra) == 2) {
    int i = provider_id(name);
    if (i > 0 &&
        strspn(model, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-:/") ==
            strlen(model)) {
      app->provider = i;
      snprintf(app->ollama.model, sizeof app->ollama.model, "%s", model);
      return true;
    }
  }
  snprintf(app->notice, sizeof app->notice,
           "Usage: /provider openai|anthropic|deepseek MODEL_ID, or /provider ollama");
  return false;
}

static size_t receive(char *data, size_t size, size_t count, void *ctx) {
  Buffer *b = ctx;
  if (size && count > (2097152 - b->len) / size)
    return 0;
  buf_append_n(b, data, size * count);
  return size * count;
}
static int progress(void *ctx, curl_off_t d, curl_off_t n, curl_off_t u, curl_off_t s) {
  (void)d;
  (void)n;
  (void)u;
  (void)s;
  App *app = ctx;
  if (now_ms() - app->last_refresh >= 500) {
    app->last_refresh = now_ms();
    render(app);
  }
  unsigned char c;
  if (web_mode) {
    if (web_cancel)
      app->cancel = true;
    return app->cancel;
  }
  if (read(0, &c, 1) == 1) {
    if (c == 3 || c == 4)
      app->quit = true;
    if (c == 27 || app->quit)
      app->cancel = true;
  }
  return app->cancel;
}
static json_object *field(json_object *obj, const char *key) {
  json_object *v = NULL;
  if (obj)
    json_object_object_get_ex(obj, key, &v);
  return v;
}
static void content(Buffer *out, json_object *text) {
  if (!json_object_is_type(text, json_type_string))
    return;
  const unsigned char *p = (const unsigned char *)json_object_get_string(text);
  for (; *p; p++)
    if ((*p >= 32 && *p != 127) || *p == '\n' || *p == '\t')
      buf_append_c(out, (char)*p);
}
static bool matches(json_object *obj, const char *s) {
  return json_object_is_type(obj, json_type_string) && !strcmp(json_object_get_string(obj), s);
}
bool cloud_chat(App *app, Buffer *out) {
  int id = app->provider;
  const Host *host = &hosts[id];
  bool claude = id == 2, ok = false;
  const char *key = keys[id][0] ? keys[id] : getenv(host->env);
  if (!key || !*key || strlen(key) >= 1024 ||
      strspn(
          key,
          "!\"#$%&'()*+,-./"
          "0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~") !=
          strlen(key)) {
    snprintf(app->notice, sizeof app->notice, "Missing or invalid key. Use /key %s",
             host->name);
    return false;
  }
  CURL *c = curl_easy_init();
  if (!c)
    return false;
  char auth[1080];
  snprintf(auth, sizeof auth, "%s%s", claude ? "x-api-key: " : "Authorization: Bearer ", key);
  struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
  headers = curl_slist_append(headers, auth);
  secure_wipe(auth, sizeof auth);
  if (claude)
    headers = curl_slist_append(headers, "anthropic-version: 2023-06-01");
  json_object *req = json_object_new_object(), *msgs = json_object_new_array();
  json_object_object_add(req, "model", json_object_new_string(app->ollama.model));
  json_object_object_add(req, "messages", msgs);
  const char *system = app->lookup_request     ? QUERY_PROMPT
                       : app->evidence_request ? EVIDENCE_PROMPT
                                               : SYSTEM_PROMPT;
  const char *single = app->lookup_request ? app->lookup_request : app->evidence_request;
  if (claude) {
    json_object_object_add(req, "system", json_object_new_string(system));
    json_object_object_add(req, "max_tokens",
                           json_object_new_int(app->lookup_request ? 128 : 4096));
  }
  for (size_t i = claude ? 1 : 0; i <= (single ? 1 : app->hist.len); i++) {
    json_object *m = json_object_new_object();
    json_object_object_add(m, "role",
                           json_object_new_string(!i       ? "system"
                                                  : single ? "user"
                                                           : app->hist.v[i - 1].role));
    json_object_object_add(m, "content",
                           json_object_new_string(!i       ? system
                                                  : single ? single
                                                           : app->hist.v[i - 1].content));
    json_object_array_add(msgs, m);
  }
  Buffer reply;
  buf_init(&reply);
  curl_easy_setopt(c, CURLOPT_URL, host->url);
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(c, CURLOPT_POSTFIELDS,
                   json_object_to_json_string_ext(req, JSON_C_TO_STRING_PLAIN));
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &reply);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, app);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
  CURLcode code = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  if (code != CURLE_OK)
    snprintf(app->notice, sizeof app->notice, "%s: %s", host->name, curl_easy_strerror(code));
  else if (status != 200)
    snprintf(app->notice, sizeof app->notice,
             "%s HTTP %ld · check credentials, model access or quota", host->name, status);
  else {
    json_object *root = json_tokener_parse(reply.data ? reply.data : "");
    json_object *usage = field(root, "usage"),
                *count = field(usage, claude ? "output_tokens" : "completion_tokens");
    if (json_object_is_type(count, json_type_int))
      app->tokens = json_object_get_int64(count);
    if (claude) {
      json_object *parts = field(root, "content");
      if (json_object_is_type(parts, json_type_array))
        for (size_t i = 0; i < json_object_array_length(parts); i++) {
          json_object *p = json_object_array_get_idx(parts, i);
          if (matches(field(p, "type"), "text"))
            content(out, field(p, "text"));
        }
      ok = matches(field(root, "stop_reason"), "end_turn");
    } else {
      json_object *choices = field(root, "choices");
      json_object *choice = json_object_is_type(choices, json_type_array)
                                ? json_object_array_get_idx(choices, 0)
                                : NULL;
      content(out, field(field(choice, "message"), "content"));
      ok = matches(field(choice, "finish_reason"), "stop");
    }
    ok = ok && out->len;
    if (!ok)
      snprintf(app->notice, sizeof app->notice,
               "Incomplete provider response; no action executed");
    if (root)
      json_object_put(root);
  }
  buf_free(&reply);
  curl_easy_cleanup(c);
  curl_slist_free_all(headers);
  json_object_put(req);
  return ok;
}

void cloud_unlock(App *app) {
  const char *err = vault_open(keys, false);
  snprintf(app->notice, sizeof app->notice, "%s", err ? err : "Vault unlocked · open /model");
}
int cloud_catalog(int id, Buffer *reply) {
  const char *urls[] = {NULL, "https://api.openai.com/v1/models",
                        "https://api.anthropic.com/v1/models?limit=1000",
                        "https://api.deepseek.com/models",
                        "https://api.oneprovider.dev/v1/models"};
  const char *key = keys[id][0] ? keys[id] : getenv(hosts[id].env);
  if (!key || !*key)
    return 0;
  if (strlen(key) >= 1024 || strpbrk(key, "\r\n"))
    return -1;
  CURL *c = curl_easy_init();
  if (!c)
    return -1;
  char auth[1080];
  snprintf(auth, sizeof auth, "%s%s", id == 2 ? "x-api-key: " : "Authorization: Bearer ", key);
  struct curl_slist *h = curl_slist_append(NULL, auth);
  secure_wipe(auth, sizeof auth);
  if (id == 2)
    h = curl_slist_append(h, "anthropic-version: 2023-06-01");
  curl_easy_setopt(c, CURLOPT_URL, urls[id]);
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 5L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, reply);
  CURLcode rc = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(c);
  curl_slist_free_all(h);
  return rc == CURLE_OK && status == 200 ? 1 : -1;
}

bool cloud_auto(void) {
  return vault_auto(keys);
}
const char *cloud_web_unlock(const char *pass, const char *confirm, bool create) {
  const char *err = vault_open_pass(keys, create, pass, confirm);
  return err ? err : "Vault unlocked";
}
const char *cloud_web_set_key(const char *provider, const char *key, bool save) {
  int id = provider_id(provider);
  if (id < 1 || !key || !*key || strlen(key) >= sizeof keys[0] ||
      strspn(key,
             "!\\\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\\\]^_`abcdefghijklmnopqrstuvwxyz{|}~") != strlen(key))
    return "Invalid provider or API key";
  char previous[1024];
  memcpy(previous, keys[id], sizeof previous);
  snprintf(keys[id], sizeof keys[id], "%s", key);
  if (save && !vault_save(keys)) {
    memcpy(keys[id], previous, sizeof previous);
    secure_wipe(previous, sizeof previous);
    return "Could not save key; unlock or create the encrypted vault first";
  }
  secure_wipe(previous, sizeof previous);
  return save ? "Key saved in encrypted vault" : "Key set in memory for this session";
}
void cloud_web_lock(void) {
  cloud_cleanup();
}
bool cloud_web_vault_unlocked(void) {
  return vault_is_unlocked();
}
