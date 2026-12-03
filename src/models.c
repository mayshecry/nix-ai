#include "app.h"
#include <poll.h>
#include <json-c/json.h>

static const char allowed[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./:-";

static int next_key(int timeout) {
  struct pollfd input = {.fd = 0, .events = POLLIN};
  unsigned char c;
  int n;
  do {
    n = poll(&input, 1, timeout);
  } while (n < 0 && errno == EINTR);
  return n > 0 && read(0, &c, 1) == 1 ? c : -1;
}

typedef struct {
  int host;
  char id[128];
  int state;
} Model;
static void append(Model **v, size_t *n, size_t *cap, int h, const char *id, int state) {
  if (!id || !*id || strlen(id) >= 128 || (state == 1 && strspn(id, allowed) != strlen(id)))
    return;
  if (*n == *cap) {
    *cap = *cap ? *cap * 2 : 64;
    *v = xrealloc(*v, *cap * sizeof **v);
  }
  Model *m = &(*v)[(*n)++];
  m->host = h;
  m->state = state;
  snprintf(m->id, sizeof m->id, "%s", id);
}
void switch_model(App *app, const char *arg) {
  Model *models = NULL;
  size_t count = 0, cap = 0;
  const char *notice = "Model unchanged";
  while (*arg == ' ')
    arg++;
  for (int h = 0; h < 5; h++) {
    if (*arg && h != app->provider)
      continue;
    Buffer body;
    buf_init(&body);
    snprintf(app->notice, sizeof app->notice, "%s",
             h ? "Checking cloud model catalogs…" : "Getting Ollama’s model list ready…");
    render(app);
    int rc = h ? cloud_catalog(h, &body) : model_catalog(app, &body) ? 1 : -1;
    size_t before = count;
    json_object *root = rc == 1 && body.data ? json_tokener_parse(body.data) : NULL,
                *list = NULL;
    if (root && json_object_object_get_ex(root, h ? "data" : "models", &list) &&
        json_object_is_type(list, json_type_array)) {
      for (size_t i = 0; i < json_object_array_length(list); i++) {
        json_object *item = json_object_array_get_idx(list, i), *tag = NULL;
        if (!json_object_object_get_ex(item, h ? "id" : "name", &tag) ||
            !json_object_is_type(tag, json_type_string))
          continue;
        const char *id = json_object_get_string(tag);
        if (h || !strcasestr(id, "cloud"))
          append(&models, &count, &cap, h, id, 1);
      }
    }
    if (root)
      json_object_put(root);
    if (h && count == before)
      append(&models, &count, &cap, h,
             rc == 0 ? "Add key or unlock vault" : "Catalog unavailable or empty",
             rc == 0 ? 0 : -1);
    buf_free(&body);
  }
  size_t cursor = 0, *matches = xrealloc(NULL, (count + 1) * sizeof *matches);
  char search[96] = {0};
  size_t used = 0;
  if (*arg) {
    while (cursor < count && (models[cursor].state != 1 || strcmp(models[cursor].id, arg)))
      cursor++;
    if (cursor == count) {
      notice = "Tag not installed or not selectable. Use /model to browse.";
      goto done;
    }
  } else
    for (;;) {
      size_t n = 0;
      for (size_t i = 0; i < count; i++)
        if (strcasestr(models[i].id, search) ||
            strcasestr(provider_name(models[i].host), search))
          matches[n++] = i;
      if (cursor >= n)
        cursor = n ? n - 1 : 0;
      term_size(&app->term);
      size_t rows = app->term.rows > 9 ? (size_t)app->term.rows - 8 : 1,
             first = cursor / rows * rows;
      printf(T_SURFACE "\033[2J\033[H" T_BADGE " N " T_SURFACE
                       "  Model library\n\n  Search: " T_MINT "%s" T_SURFACE "\n\n",
             search);
      bool local = false, cloud = false;
      for (size_t j = first; j < n && j < first + rows; j++) {
        Model *m = models + matches[j];
        if (!m->host && !local) {
          puts(T_MUTED "  LOCAL MODELS");
          local = true;
        }
        if (m->host && !cloud) {
          puts(T_MUTED "  CLOUD MODELS · sends future messages to selected provider");
          cloud = true;
        }
        printf("%s %s  %-11s %.*s" T_SURFACE "\n", j == cursor ? T_BADGE : T_TEXT,
               j == cursor ? ">" : " ", provider_name(m->host),
               app->term.cols > 20 ? app->term.cols - 18 : 1, m->id);
      }
      if (!n)
        puts("  No matching models");
      printf("\033[%d;1H" T_MUTED "Type to search · arrows move · Enter select · Esc cancel",
             app->term.rows - 1);
      fflush(stdout);
      int k = next_key(-1);
      if (k == 27) {
        if (next_key(100) != '[')
          goto done;
        int a = next_key(100);
        if (a == 'A' && cursor)
          cursor--;
        if (a == 'B' && cursor + 1 < n)
          cursor++;
        continue;
      }
      if (k < 0 || k == 3 || k == 4)
        goto done;
      if (k == '\r' || k == '\n') {
        if (n) {
          cursor = matches[cursor];
          break;
        }
        continue;
      }
      if (k == 127 || k == 8) {
        if (used)
          search[--used] = 0;
        cursor = 0;
      } else if (k >= 32 && k < 127 && used < sizeof search - 1) {
        search[used++] = (char)k;
        search[used] = 0;
        cursor = 0;
      }
    }
  Model *m = &models[cursor];
  if (!m->state) {
    cloud_key(app, provider_name(m->host));
    free(matches);
    free(models);
    return;
  }
  if (m->state < 0) {
    notice = "Catalog unavailable; check key or use /provider PROVIDER MODEL_ID";
    goto done;
  }
  app->provider = m->host;
  snprintf(app->ollama.model, sizeof app->ollama.model, "%s", m->id);
  if (!m->host)
    snprintf(selected_model, 128, "%s", m->id);
  notice = "Model selected · applies to next message";
done:
  snprintf(app->notice, sizeof app->notice, "%s", notice);
  free(matches);
  free(models);
}
