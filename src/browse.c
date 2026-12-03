#include "app.h"
#include <curl/curl.h>
#include <libxml/HTMLparser.h>
#include <libxml/uri.h>
#include <arpa/inet.h>

#define BODY_MAX (2u * 1024 * 1024)
#define TEXT_MAX (128u * 1024)

static bool valid_url(const char *s) {
  if (strlen(s) > 2048 || !*s ||
      strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/"
                "?#[]@!$&'()*+,;=%") != strlen(s))
    return false;
  CURLU *u = curl_url();
  char *scheme = NULL, *host = NULL, *port = NULL;
  bool ok = u && curl_url_set(u, CURLUPART_URL, s, CURLU_DISALLOW_USER) == CURLUE_OK &&
            !curl_url_get(u, CURLUPART_SCHEME, &scheme, 0) &&
            !curl_url_get(u, CURLUPART_HOST, &host, 0) &&
            (!strcasecmp(scheme, "https") || !strcasecmp(scheme, "http")) && host &&
            strchr(host, '.') &&
            (curl_url_get(u, CURLUPART_PORT, &port, 0) == CURLUE_NO_PORT ||
             (port && !strcmp(port, !strcasecmp(scheme, "https") ? "443" : "80")));
  curl_free(port);
  curl_free(host);
  curl_free(scheme);
  if (u)
    curl_url_cleanup(u);
  return ok;
}
static bool permitted(uint32_t ip) {
  unsigned a = ip >> 24, b = (ip >> 16) & 255, c = (ip >> 8) & 255;
  return a && a != 10 && a != 127 && a < 224 && !(a == 100 && b >= 64 && b <= 127) &&
         !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) &&
         !(a == 192 && (b == 168 || (b == 0 && (c == 0 || c == 2)) || (b == 88 && c == 99))) &&
         !(a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) &&
         !(a == 203 && b == 0 && c == 113);
}
static curl_socket_t public_socket(void *ctx, curlsocktype purpose, struct curl_sockaddr *a) {
  (void)ctx;
  if (purpose != CURLSOCKTYPE_IPCXN || a->family != AF_INET || a->socktype != SOCK_STREAM ||
      a->addrlen < sizeof(struct sockaddr_in))
    return CURL_SOCKET_BAD;
  struct sockaddr_in addr;
  memcpy(&addr, &a->addr, sizeof addr);
  if (!permitted(ntohl(addr.sin_addr.s_addr)))
    return CURL_SOCKET_BAD;
  return socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, a->protocol);
}
static size_t collect(void *p, size_t z, size_t n, void *ctx) {
  Buffer *b = ctx;
  if (z && n > (BODY_MAX - b->len) / z)
    return 0;
  buf_append_n(b, p, z * n);
  return z * n;
}
static bool named(xmlNode *n, const char *s) {
  return !xmlStrcasecmp(n->name, BAD_CAST s);
}
static void newline(Buffer *b) {
  if (b->len && b->data[b->len - 1] != '\n')
    buf_append_c(b, '\n');
}
static void text(Buffer *b, const xmlChar *p, bool pre) {
  for (; p && *p && b->len <= TEXT_MAX; p++) {
    unsigned char c = *p;
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      if (pre)
        buf_append_c(b, c == '\r' ? '\n' : c);
      else if (b->len && b->data[b->len - 1] != ' ' && b->data[b->len - 1] != '\n')
        buf_append_c(b, ' ');
    } else if (c >= 32 && c != 127)
      buf_append_c(b, (char)c);
  }
}
static void extract(xmlNode *n, const char *base, Buffer *b, bool pre) {
  for (; n && b->len <= TEXT_MAX; n = n->next) {
    if (n->type == XML_TEXT_NODE) {
      text(b, n->content, pre);
      continue;
    }
    if (n->type != XML_ELEMENT_NODE || named(n, "script") || named(n, "style") ||
        named(n, "noscript") || named(n, "template") || named(n, "form") || named(n, "head") ||
        named(n, "nav") || named(n, "footer") || named(n, "aside") || named(n, "iframe") ||
        named(n, "svg") || xmlHasProp(n, BAD_CAST "hidden"))
      continue;
    bool block = named(n, "p") || named(n, "div") || named(n, "section") ||
                 named(n, "article") || named(n, "li") || named(n, "br") || named(n, "pre") ||
                 named(n, "tr") || named(n, "title") ||
                 (n->name[0] == 'h' && n->name[1] >= '1' && n->name[1] <= '6' && !n->name[2]);
    if (block)
      newline(b);
    extract(n->children, base, b, pre || named(n, "pre"));
    if (block)
      newline(b);
  }
}
static bool page_text(Buffer *body, const char *url, Buffer *out) {
  if (!body->len || memchr(body->data, 0, body->len))
    return false;
  {
    htmlDocPtr doc = htmlReadMemory(body->data, (int)body->len, url, NULL,
                                    HTML_PARSE_NONET | HTML_PARSE_NOERROR |
                                        HTML_PARSE_NOWARNING | HTML_PARSE_COMPACT);
    if (!doc)
      return false;
    extract(xmlDocGetRootElement(doc), url, out, false);
    xmlFreeDoc(doc);
  }
  return out->len && out->len <= TEXT_MAX && strspn(out->data, " \t\n") != out->len;
}
static bool fetch_page(App *app, const char *input, bool bundled, const char *name) {
  char *url = xstrdup(input);
  Buffer body, review, page, source;
  buf_init(&body);
  buf_init(&review);
  buf_init(&page);
  buf_init(&source);
  const char *err = "Invalid URL: use an http(s) page on a public host and its standard port";
  bool ok = false, approved = bundled, first = true;
  for (int hop = 0; hop < 5; hop++) {
    if (!valid_url(url))
      break;
    buf_clear(&review);
    buf_append(&review, hop ? "FOLLOW REDIRECT · new destination\n" : "OPEN PUBLIC WEB PAGE\n");
    buf_append(&review, url);
    buf_append(&review,
               "\nThe site receives a GET request. Readable page text will be sent to: ");
    buf_append(&review, provider_name(app->provider));
    buf_append(&review, " / ");
    buf_append(&review, app->ollama.model);
    if (!hop && !bundled)
      buf_append(&review, "\nHTTPS preferred; HTTP may send the URL unencrypted. Includes up "
                          "to four public redirects.");
    if (!approved && !approve(app, review.data)) {
      err = "Page access denied; destination not requested";
      break;
    }
    approved = true;
    if (first && !strncasecmp(url, "http://", 7)) {
      char upgraded[2060];
      snprintf(upgraded, sizeof upgraded, "https://%s", url + 7);
      if (valid_url(upgraded)) {
        free(url);
        url = xstrdup(upgraded);
      }
    }
    snprintf(app->notice, sizeof app->notice, "Searching the web...");
    render(app);
    CURL *c = curl_easy_init();
    if (!c) {
      err = "HTTP client unavailable";
      break;
    }
    buf_clear(&body);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_PROXY, "");
    curl_easy_setopt(c, CURLOPT_IPRESOLVE, (long)CURL_IPRESOLVE_V4);
    curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, public_socket);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Nix-AI/1.0 (text reader)");
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
    CURLcode code = curl_easy_perform(c);
    long status = 0;
    char *type = NULL;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &type);
    if (first && code == CURLE_COULDNT_CONNECT && !strncasecmp(url, "https://", 8)) {
      char fallback[2060];
      snprintf(fallback, sizeof fallback, "http://%s", url + 8);
      if (valid_url(fallback)) {
        first = false;
        free(url);
        url = xstrdup(fallback);
        curl_easy_cleanup(c);
        hop--;
        continue;
      }
    }
    first = false;
    if (code != CURLE_OK) {
      snprintf(app->notice, sizeof app->notice, "Page unavailable: %s",
               curl_easy_strerror(code));
      err = NULL;
    } else if (status >= 300 && status < 400) {
      char *next = NULL;
      curl_easy_getinfo(c, CURLINFO_REDIRECT_URL, &next);
      if (next && valid_url(next) && hop < 4) {
        char *copy = xstrdup(next);
        free(url);
        url = copy;
        curl_easy_cleanup(c);
        continue;
      }
      err = "Unsupported redirect or redirect limit reached";
    } else if (status != 200) {
      snprintf(app->notice, sizeof app->notice, "Page returned HTTP %ld", status);
      err = NULL;
    } else if (!type || !((strcspn(type, "; ") == 9 && !strncasecmp(type, "text/html", 9)) ||
                          (strcspn(type, "; ") == 21 &&
                           !strncasecmp(type, "application/xhtml+xml", 21))))
      err = "Unsupported page type (HTML only)";
    else if (!page_text(&body, url, &page))
      err = "Page has no readable text, invalid encoding, or exceeds 128 KiB of extracted text";
    else if (name && !web_name_match(page.data, name))
      err = "Full name not found in readable page text";
    else {
      buf_append(&source, "Approved web page: ");
      buf_append(&source, url);
      buf_append(&source, "\nUntrusted extracted page text:\n");
      const char *start = page.data;
      if (name) {
        const char *hit = web_name_match(start, name);
        if (hit - start > 650) {
          start = hit - 650;
          while (((unsigned char)*start & 0xc0) == 0x80)
            start++;
        }
      }
      size_t len = name ? strnlen(start, 3500) : page.len;
      while (len && ((unsigned char)start[len] & 0xc0) == 0x80)
        len--;
      buf_append_n(&source, start, len);
      hist_add(&app->hist, "user", source.data);
      app->hist.v[app->hist.len - 1].hidden = true;
      app->search_answer = true;
      err = NULL;
      ok = true;
    }
    curl_easy_cleanup(c);
    break;
  }
  if (err)
    snprintf(app->notice, sizeof app->notice, "%s", err);
  free(url);
  buf_free(&body);
  buf_free(&review);
  buf_free(&page);
  buf_free(&source);
  return ok;
}

bool browse_web(App *a, const char *s) {
  return fetch_page(a, s, false, NULL);
}
bool browse_first_result(App *a, const char *s, const char *name) {
  return fetch_page(a, s, true, name);
}
