#include "app.h"
static void *xmalloc(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) {
    perror("malloc");
    exit(1);
  }
  return p;
}
void *xrealloc(void *p, size_t n) {
  void *q = realloc(p, n ? n : 1);
  if (!q) {
    perror("realloc");
    exit(1);
  }
  return q;
}
char *xstrdup(const char *s) {
  size_t n = strlen(s);
  char *p = xmalloc(n + 1);
  memcpy(p, s, n + 1);
  return p;
}
int cloexec_pipe(int fd[2]) {
  if (pipe(fd))
    return -1;
  for (int i = 0; i < 2; i++) {
    int flags = fcntl(fd[i], F_GETFD);
    if (flags < 0 || fcntl(fd[i], F_SETFD, flags | FD_CLOEXEC) < 0) {
      int saved = errno;
      close(fd[0]);
      close(fd[1]);
      errno = saved;
      return -1;
    }
  }
  return 0;
}
void secure_wipe(void *p, size_t n) {
  if (!p)
    return;
  volatile unsigned char *v = (volatile unsigned char *)p;
  while (n--)
    *v++ = 0;
}
int64_t now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
void buf_init(Buffer *b) {
  b->data = NULL;
  b->len = 0;
  b->cap = 0;
}
static void buf_reserve(Buffer *b, size_t need) {
  if (need <= b->cap)
    return;
  size_t nc = b->cap ? b->cap : 256;
  while (nc < need)
    nc *= 2;
  b->data = xrealloc(b->data, nc);
  b->cap = nc;
}
void buf_append_n(Buffer *b, const char *s, size_t n) {
  if (!s || n == 0)
    return;
  buf_reserve(b, b->len + n + 1);
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}
void buf_append(Buffer *b, const char *s) {
  buf_append_n(b, s, strlen(s));
}
void buf_append_c(Buffer *b, char c) {
  buf_append_n(b, &c, 1);
}
void buf_clear(Buffer *b) {
  if (b->data)
    memset(b->data, 0, b->cap);
  b->len = 0;
  if (b->data)
    b->data[0] = '\0';
}
void buf_free(Buffer *b) {
  if (b->data) {
    secure_wipe(b->data, b->cap);
    free(b->data);
  }
  b->data = NULL;
  b->len = 0;
  b->cap = 0;
}
void hist_init(History *h) {
  h->v = NULL;
  h->len = 0;
  h->cap = 0;
}
void hist_add(History *h, const char *role, const char *content) {
  if (h->len == h->cap) {
    size_t nc = h->cap ? h->cap * 2 : 8;
    h->v = xrealloc(h->v, nc * sizeof(Message));
    h->cap = nc;
  }
  h->v[h->len].hidden = false;
  h->v[h->len].stats[0] = 0;
  h->v[h->len].role = xstrdup(role);
  h->v[h->len].content = xstrdup(content);
  h->len++;
}
void hist_wipe(History *h) {
  for (size_t i = 0; i < h->len; i++) {
    if (h->v[i].role) {
      secure_wipe(h->v[i].role, strlen(h->v[i].role));
      free(h->v[i].role);
    }
    if (h->v[i].content) {
      secure_wipe(h->v[i].content, strlen(h->v[i].content));
      free(h->v[i].content);
    }
  }
  if (h->v) {
    secure_wipe(h->v, h->cap * sizeof(Message));
    free(h->v);
  }
  h->v = NULL;
  h->len = 0;
  h->cap = 0;
}
void hist_free(History *h) {
  hist_wipe(h);
}
void input_init(Input *in) {
  in->buf = NULL;
  in->len = 0;
  in->cap = 0;
  in->cur = 0;
}
void input_reserve(Input *in, size_t need) {
  if (need <= in->cap)
    return;
  size_t nc = in->cap ? in->cap : 128;
  while (nc < need)
    nc *= 2;
  in->buf = xrealloc(in->buf, nc);
  in->cap = nc;
}
void input_insert(Input *in, char c) {
  input_reserve(in, in->len + 2);
  memmove(in->buf + in->cur + 1, in->buf + in->cur, in->len - in->cur);
  in->buf[in->cur] = c;
  in->len++;
  in->cur++;
  in->buf[in->len] = '\0';
}
void input_backspace(Input *in) {
  if (in->cur == 0 || in->len == 0)
    return;
  memmove(in->buf + in->cur - 1, in->buf + in->cur, in->len - in->cur);
  in->len--;
  in->cur--;
  in->buf[in->len] = '\0';
}
void input_delete(Input *in) {
  if (in->cur >= in->len)
    return;
  memmove(in->buf + in->cur, in->buf + in->cur + 1, in->len - in->cur - 1);
  in->len--;
  in->buf[in->len] = '\0';
}
void input_clear(Input *in) {
  if (in->buf)
    memset(in->buf, 0, in->cap);
  in->len = 0;
  in->cur = 0;
  if (in->buf)
    in->buf[0] = '\0';
}
void input_free(Input *in) {
  if (in->buf) {
    secure_wipe(in->buf, in->cap);
    free(in->buf);
  }
  in->buf = NULL;
  in->len = 0;
  in->cap = 0;
  in->cur = 0;
}
char *input_take(Input *in) {
  char *s = xstrdup(in->buf ? in->buf : "");
  input_clear(in);
  return s;
}
