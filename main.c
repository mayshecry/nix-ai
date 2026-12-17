#define _GNU_SOURCE 1
#define _POSIX_C_SOURCE 200809 L#include <arpa/inet.h>

#include <ctype.h>

#include <errno.h>

#include <fcntl.h>

#include <netdb.h>

#include <signal.h>

#include <stdbool.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <sys/ioctl.h>

#include <sys/select.h>

#include <sys/socket.h>

#include <sys/stat.h>

#include <sys/types.h>

#include <termios.h>

#include <time.h>

#include <sys/wait.h>

#include <sys/resource.h>

#include <unistd.h>

#define DEFAULT_MODEL "llama2-uncensored:7b"
#define DEFAULT_HOST "localhost"
#define DEFAULT_PORT 11434
#define WIPE_MS 60000
#define READER_BUF 16384
#define C_RESET "\x1b[0m"
#define C_BOLD "\x1b[1m"
#define C_DIM "\x1b[2m"
#define C_CYAN "\x1b[36m"
#define C_GREEN "\x1b[32m"
#define C_YELLOW "\x1b[33m"
#define C_MAGENTA "\x1b[35m"
#define C_RED "\x1b[31m"
#define C_WHITE "\x1b[97m"
static
const char * SYSTEM_PROMPT = "You are an expert coding assistant. Strict rules: never output code comments in any language. No line comments. No block comments. No hash comments. Output clean optimized production code only. Be concise. When asked to write code output only code blocks without explanations unless asked. Zero comments means zero comment syntax.";
static int64_t g_wipe_ms = WIPE_MS;
static volatile sig_atomic_t g_winch = 0;
static void * xmalloc(size_t n) {
  void * p = malloc(n ? n : 1);
  if (!p) {
    perror("malloc");
    exit(1);
  }
  return p;
}
static void * xrealloc(void * p, size_t n) {
  void * q = realloc(p, n ? n : 1);
  if (!q) {
    perror("realloc");
    exit(1);
  }
  return q;
}
static char * xstrdup(const char * s) {
  size_t n = strlen(s);
  char * p = xmalloc(n + 1);
  memcpy(p, s, n + 1);
  return p;
}
static void secure_wipe(void * p, size_t n) {
  if (!p) return;
  volatile unsigned char * v = (volatile unsigned char * ) p;
  while (n--) * v++ = 0;
}
static int64_t now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, & ts);
  return (int64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
typedef struct {
  char * data;
  size_t len;
  size_t cap;
}
Buffer;
static void buf_init(Buffer * b) {
  b -> data = NULL;
  b -> len = 0;
  b -> cap = 0;
}
static void buf_reserve(Buffer * b, size_t need) {
  if (need <= b -> cap) return;
  size_t nc = b -> cap ? b -> cap : 256;
  while (nc < need) nc *= 2;
  b -> data = xrealloc(b -> data, nc);
  b -> cap = nc;
}
static void buf_append_n(Buffer * b,
  const char * s, size_t n) {
  if (!s || n == 0) return;
  buf_reserve(b, b -> len + n + 1);
  memcpy(b -> data + b -> len, s, n);
  b -> len += n;
  b -> data[b -> len] = '\0';
}
static void buf_append(Buffer * b,
  const char * s) {
  buf_append_n(b, s, strlen(s));
}
static void buf_append_c(Buffer * b, char c) {
  buf_append_n(b, & c, 1);
}
static void buf_clear(Buffer * b) {
  if (b -> data) memset(b -> data, 0, b -> cap);
  b -> len = 0;
  if (b -> data) b -> data[0] = '\0';
}
static void buf_free(Buffer * b) {
  if (b -> data) {
    secure_wipe(b -> data, b -> cap);
    free(b -> data);
  }
  b -> data = NULL;
  b -> len = 0;
  b -> cap = 0;
}
static bool kw_eq(const char * s, size_t n,
  const char * k) {
  return strlen(k) == n && memcmp(s, k, n) == 0;
}
static bool is_keyword(const char * s, size_t n) {
  if (n == 0) return false;
  char c = s[0];
  if (c == 'a') {
    if (kw_eq(s, n, "abstract")) return true;
    if (kw_eq(s, n, "as")) return true;
    if (kw_eq(s, n, "asm")) return true;
    if (kw_eq(s, n, "auto")) return true;
    if (kw_eq(s, n, "await")) return true;
    if (kw_eq(s, n, "and")) return true;
  }
  if (c == 'b') {
    if (kw_eq(s, n, "base")) return true;
    if (kw_eq(s, n, "bool")) return true;
    if (kw_eq(s, n, "boolean")) return true;
    if (kw_eq(s, n, "break")) return true;
    if (kw_eq(s, n, "byte")) return true;
  }
  if (c == 'c') {
    if (kw_eq(s, n, "case")) return true;
    if (kw_eq(s, n, "catch")) return true;
    if (kw_eq(s, n, "char")) return true;
    if (kw_eq(s, n, "class")) return true;
    if (kw_eq(s, n, "const")) return true;
    if (kw_eq(s, n, "constexpr")) return true;
    if (kw_eq(s, n, "continue")) return true;
  }
  if (c == 'd') {
    if (kw_eq(s, n, "decltype")) return true;
    if (kw_eq(s, n, "default")) return true;
    if (kw_eq(s, n, "defer")) return true;
    if (kw_eq(s, n, "delete")) return true;
    if (kw_eq(s, n, "do")) return true;
    if (kw_eq(s, n, "double")) return true;
  }
  if (c == 'e') {
    if (kw_eq(s, n, "else")) return true;
    if (kw_eq(s, n, "enum")) return true;
    if (kw_eq(s, n, "explicit")) return true;
    if (kw_eq(s, n, "export")) return true;
    if (kw_eq(s, n, "extends")) return true;
    if (kw_eq(s, n, "extern")) return true;
  }
  if (c == 'f') {
    if (kw_eq(s, n, "false")) return true;
    if (kw_eq(s, n, "final")) return true;
    if (kw_eq(s, n, "finally")) return true;
    if (kw_eq(s, n, "float")) return true;
    if (kw_eq(s, n, "for")) return true;
    if (kw_eq(s, n, "foreach")) return true;
    if (kw_eq(s, n, "friend")) return true;
    if (kw_eq(s, n, "from")) return true;
    if (kw_eq(s, n, "func")) return true;
    if (kw_eq(s, n, "function")) return true;
  }
  if (c == 'g') {
    if (kw_eq(s, n, "go")) return true;
    if (kw_eq(s, n, "goto")) return true;
  }
  if (c == 'i') {
    if (kw_eq(s, n, "if")) return true;
    if (kw_eq(s, n, "import")) return true;
    if (kw_eq(s, n, "in")) return true;
    if (kw_eq(s, n, "inline")) return true;
    if (kw_eq(s, n, "instanceof")) return true;
    if (kw_eq(s, n, "int")) return true;
    if (kw_eq(s, n, "interface")) return true;
    if (kw_eq(s, n, "is")) return true;
  }
  if (c == 'l') {
    if (kw_eq(s, n, "lambda")) return true;
    if (kw_eq(s, n, "let")) return true;
    if (kw_eq(s, n, "long")) return true;
  }
  if (c == 'm') {
    if (kw_eq(s, n, "mutable")) return true;
  }
  if (c == 'n') {
    if (kw_eq(s, n, "namespace")) return true;
    if (kw_eq(s, n, "new")) return true;
    if (kw_eq(s, n, "nil")) return true;
    if (kw_eq(s, n, "none")) return true;
    if (kw_eq(s, n, "not")) return true;
    if (kw_eq(s, n, "null")) return true;
    if (kw_eq(s, n, "nullptr")) return true;
  }
  if (c == 'o') {
    if (kw_eq(s, n, "of")) return true;
    if (kw_eq(s, n, "or")) return true;
  }
  if (c == 'p') {
    if (kw_eq(s, n, "package")) return true;
    if (kw_eq(s, n, "private")) return true;
    if (kw_eq(s, n, "protected")) return true;
    if (kw_eq(s, n, "public")) return true;
  }
  if (c == 'r') {
    if (kw_eq(s, n, "raise")) return true;
    if (kw_eq(s, n, "return")) return true;
  }
  if (c == 's') {
    if (kw_eq(s, n, "short")) return true;
    if (kw_eq(s, n, "signed")) return true;
    if (kw_eq(s, n, "sizeof")) return true;
    if (kw_eq(s, n, "static")) return true;
    if (kw_eq(s, n, "struct")) return true;
    if (kw_eq(s, n, "super")) return true;
    if (kw_eq(s, n, "switch")) return true;
    if (kw_eq(s, n, "synchronized")) return true;
  }
  if (c == 't') {
    if (kw_eq(s, n, "template")) return true;
    if (kw_eq(s, n, "this")) return true;
    if (kw_eq(s, n, "throw")) return true;
    if (kw_eq(s, n, "throws")) return true;
    if (kw_eq(s, n, "true")) return true;
    if (kw_eq(s, n, "try")) return true;
    if (kw_eq(s, n, "typedef")) return true;
    if (kw_eq(s, n, "type")) return true;
    if (kw_eq(s, n, "typeof")) return true;
  }
  if (c == 'u') {
    if (kw_eq(s, n, "union")) return true;
    if (kw_eq(s, n, "unsigned")) return true;
    if (kw_eq(s, n, "using")) return true;
  }
  if (c == 'v') {
    if (kw_eq(s, n, "var")) return true;
    if (kw_eq(s, n, "virtual")) return true;
    if (kw_eq(s, n, "void")) return true;
    if (kw_eq(s, n, "volatile")) return true;
  }
  if (c == 'w') {
    if (kw_eq(s, n, "while")) return true;
    if (kw_eq(s, n, "with")) return true;
  }
  if (c == 'y') {
    if (kw_eq(s, n, "yield")) return true;
  }
  return false;
}
static void append_highlighted(Buffer * out,
  const char * line, size_t len) {
  size_t i = 0;
  while (i < len) {
    char c = line[i];
    if (c == '"' || c == '\'') {
      char q = c;
      size_t j = i + 1;
      while (j < len && line[j] != q) {
        if (line[j] == '\\' && j + 1 < len) j++;
        j++;
      }
      if (j < len) j++;
      buf_append(out, C_GREEN);
      buf_append_n(out, line + i, j - i);
      buf_append(out, C_RESET);
      i = j;
      continue;
    }
    if (c == '/' && i + 1 < len && line[i + 1] == '/') {
      buf_append(out, C_DIM);
      buf_append_n(out, line + i, len - i);
      buf_append(out, C_RESET);
      break;
    }
    if (c == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t')) {
      buf_append(out, C_MAGENTA);
      buf_append_n(out, line + i, len - i);
      buf_append(out, C_RESET);
      break;
    }
    if (isdigit((unsigned char) c)) {
      size_t j = i;
      while (j < len && (isalnum((unsigned char) line[j]) || line[j] == '.' || line[j] == '_')) j++;
      buf_append(out, C_YELLOW);
      buf_append_n(out, line + i, j - i);
      buf_append(out, C_RESET);
      i = j;
      continue;
    }
    if (isalpha((unsigned char) c) || c == '_' || c == '$') {
      size_t j = i;
      while (j < len && (isalnum((unsigned char) line[j]) || line[j] == '_' || line[j] == '$')) j++;
      size_t wlen = j - i;
      if (is_keyword(line + i, wlen)) {
        buf_append(out, C_BOLD);
        buf_append(out, C_CYAN);
        buf_append_n(out, line + i, wlen);
        buf_append(out, C_RESET);
      } else if (wlen > 0 && line[i] >= 'A' && line[i] <= 'Z') {
        buf_append(out, C_MAGENTA);
        buf_append_n(out, line + i, wlen);
        buf_append(out, C_RESET);
      } else buf_append_n(out, line + i, wlen);
      i = j;
      continue;
    }
    buf_append_c(out, c);
    i++;
  }
}
static void append_json_escaped(Buffer * out,
  const char * s) {
  buf_append_c(out, '"');
  for (const char * p = s;* p; p++) {
    unsigned char c = (unsigned char) * p;
    if (c == '"') buf_append(out, "\\\"");
    else if (c == '\\') buf_append(out, "\\\\");
    else if (c == '\n') buf_append(out, "\\n");
    else if (c == '\r') buf_append(out, "\\r");
    else if (c == '\t') buf_append(out, "\\t");
    else if (c == '\b') buf_append(out, "\\b");
    else if (c == '\f') buf_append(out, "\\f");
    else if (c < 0x20) {
      char tmp[8];
      snprintf(tmp, sizeof tmp, "\\u%04x", c);
      buf_append(out, tmp);
    } else buf_append_c(out, (char) c);
  }
  buf_append_c(out, '"');
}
static bool extract_string_field(const char * json, size_t len,
  const char * field, Buffer * out) {
  size_t flen = strlen(field);
  for (size_t i = 0; i + flen + 1 < len; i++) {
    if (memcmp(json + i, field, flen) != 0) continue;
    size_t j = i + flen;
    while (j < len && (json[j] == ' ' || json[j] == '\t' || json[j] == ':' || json[j] == '\r' || json[j] == '\n')) j++;
    if (j >= len || json[j] != '"') continue;
    j++;
    while (j < len) {
      char c = json[j];
      if (c == '"') return true;
      if (c == '\\' && j + 1 < len) {
        char e = json[j + 1];
        if (e == 'n') {
          buf_append_c(out, '\n');
          j += 2;
        } else if (e == 't') {
          buf_append_c(out, '\t');
          j += 2;
        } else if (e == 'r') {
          j += 2;
        } else if (e == 'b') {
          j += 2;
        } else if (e == 'f') {
          j += 2;
        } else if (e == '"' || e == '\\' || e == '/') {
          buf_append_c(out, e);
          j += 2;
        } else if (e == 'u' && j + 5 < len) {
          unsigned code = 0;
          for (int k = 0; k < 4; k++) {
            char h = json[j + 2 + k];
            code <<= 4;
            if (h >= '0' && h <= '9') code += (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') code += (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code += (unsigned)(h - 'A' + 10);
          }
          if (code < 32 || code == 127) {} else if (code < 0x80) buf_append_c(out, (char) code);
          else if (code < 0x800) {
            buf_append_c(out, (char)(0xC0 | (code >> 6)));
            buf_append_c(out, (char)(0x80 | (code & 0x3F)));
          } else {
            buf_append_c(out, (char)(0xE0 | (code >> 12)));
            buf_append_c(out, (char)(0x80 | ((code >> 6) & 0x3F)));
            buf_append_c(out, (char)(0x80 | (code & 0x3F)));
          }
          j += 6;
        } else {
          j += 2;
        }
        continue;
      }
      if ((unsigned char) c >= 32 && c != 127) {
        buf_append_c(out, c);
      }
      j++;
    }
    return true;
  }
  return false;
}
typedef struct {
  char * role;
  char * content;
}
Message;
typedef struct {
  Message * v;
  size_t len;
  size_t cap;
}
History;
static void hist_init(History * h) {
  h -> v = NULL;
  h -> len = 0;
  h -> cap = 0;
}
static void hist_add(History * h,
  const char * role,
    const char * content) {
  if (h -> len == h -> cap) {
    size_t nc = h -> cap ? h -> cap * 2 : 8;
    h -> v = xrealloc(h -> v, nc * sizeof(Message));
    h -> cap = nc;
  }
  h -> v[h -> len].role = xstrdup(role);
  h -> v[h -> len].content = xstrdup(content);
  h -> len++;
}
static void hist_wipe(History * h) {
  for (size_t i = 0; i < h -> len; i++) {
    if (h -> v[i].role) {
      secure_wipe(h -> v[i].role, strlen(h -> v[i].role));
      free(h -> v[i].role);
    }
    if (h -> v[i].content) {
      secure_wipe(h -> v[i].content, strlen(h -> v[i].content));
      free(h -> v[i].content);
    }
  }
  if (h -> v) {
    secure_wipe(h -> v, h -> cap * sizeof(Message));
    free(h -> v);
  }
  h -> v = NULL;
  h -> len = 0;
  h -> cap = 0;
}
static void hist_free(History * h) {
  hist_wipe(h);
}
typedef struct {
  char * buf;
  size_t len;
  size_t cap;
  size_t cur;
}
Input;
static void input_init(Input * in) {
  in -> buf = NULL;
  in -> len = 0;
  in -> cap = 0;
  in -> cur = 0;
}
static void input_reserve(Input * in, size_t need) {
  if (need <= in -> cap) return;
  size_t nc = in -> cap ? in -> cap : 128;
  while (nc < need) nc *= 2;
  in -> buf = xrealloc(in -> buf, nc);
  in -> cap = nc;
}
static void input_insert(Input * in, char c) {
  input_reserve(in, in -> len + 2);
  memmove(in -> buf + in -> cur + 1, in -> buf + in -> cur, in -> len - in -> cur);
  in -> buf[in -> cur] = c;
  in -> len++;
  in -> cur++;
  in -> buf[in -> len] = '\0';
}
static void input_backspace(Input * in) {
  if (in -> cur == 0 || in -> len == 0) return;
  memmove(in -> buf + in -> cur - 1, in -> buf + in -> cur, in -> len - in -> cur);
  in -> len--;
  in -> cur--;
  in -> buf[in -> len] = '\0';
}
static void input_delete(Input * in) {
  if (in -> cur >= in -> len) return;
  memmove(in -> buf + in -> cur, in -> buf + in -> cur + 1, in -> len - in -> cur - 1);
  in -> len--;
  in -> buf[in -> len] = '\0';
}
static void input_clear(Input * in) {
  if (in -> buf) memset(in -> buf, 0, in -> cap);
  in -> len = 0;
  in -> cur = 0;
  if (in -> buf) in -> buf[0] = '\0';
}
static void input_free(Input * in) {
  if (in -> buf) {
    secure_wipe(in -> buf, in -> cap);
    free(in -> buf);
  }
  in -> buf = NULL;
  in -> len = 0;
  in -> cap = 0;
  in -> cur = 0;
}
static char * input_take(Input * in) {
  char * s = xstrdup(in -> buf ? in -> buf : "");
  input_clear(in);
  return s;
}
typedef struct {
  int rows;
  int cols;
  struct termios orig;
  bool active;
}
Term;
static void on_winch(int sig) {
  (void) sig;
  g_winch = 1;
}
static void term_init(Term * t) {
  memset(t, 0, sizeof * t);
  t -> rows = 24;
  t -> cols = 80;
  if (tcgetattr(STDIN_FILENO, & t -> orig) != 0) return;
  struct termios raw = t -> orig;
  raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
  raw.c_oflag |= OPOST | ONLCR;
  raw.c_cflag |= (CS8);
  raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  if (tcsetattr(STDIN_FILENO, TCSANOW, & raw) != 0) return;
  t -> active = true;
  struct sigaction sa;
  memset( & sa, 0, sizeof sa);
  sa.sa_handler = on_winch;
  sigaction(SIGWINCH, & sa, NULL);
}
static void term_restore(Term * t) {
  if (t -> active) tcsetattr(STDIN_FILENO, TCSANOW, & t -> orig);
  t -> active = false;
}
static void term_size(Term * t) {
  struct winsize ws;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, & ws) == 0 && ws.ws_col > 10 && ws.ws_row > 5) {
    t -> cols = ws.ws_col;
    t -> rows = ws.ws_row;
  }
  g_winch = 0;
}
typedef struct {
  char host[256];
  int port;
  char model[128];
}
Ollama;
typedef struct App App;
struct App {
  Term term;
  History hist;
  Input input;
  Ollama ollama;
  Buffer response;
  Buffer frame;
  bool generating;
  bool quit;
  bool cancel;
  int64_t wipe_deadline;
  char notice[160];
  char * input_hist[64];
  size_t input_hist_len;
  size_t input_hist_pos;
  bool connected;
};
static void render(App * app);
typedef struct {
  int fd;
  char buf[READER_BUF];
  size_t pos;
  size_t len;
  bool chunked;
  size_t chunk_left;
  bool chunk_done;
  bool eof;
  long content_left;
  bool has_cl;
}
Reader;
static bool reader_fill(Reader * r, App * app) {
  if (r -> pos < r -> len) return true;
  if (r -> eof) return false;
  while (r -> pos >= r -> len) {
    if (app) {
      unsigned char key;
      if (read(STDIN_FILENO, & key, 1) == 1) {
        if (key == 3 || key == 4) app -> quit = true;
        if (key == 27 || app -> quit) app -> cancel = true;
      }
      if (app -> cancel) return false;
    }
    fd_set rf;
    FD_ZERO( & rf);
    FD_SET(r -> fd, & rf);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 100000;
    int s = select(r -> fd + 1, & rf, NULL, NULL, & tv);
    if (s < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (s == 0) {
      if (app) render(app);
      continue;
    }
    ssize_t n = read(r -> fd, r -> buf, sizeof r -> buf);
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
      if (errno == EINTR) continue;
      return false;
    }
    if (n == 0) {
      r -> eof = true;
      return false;
    }
    r -> pos = 0;
    r -> len = (size_t) n;
    if (r -> has_cl && !r -> chunked) {
      if ((long) r -> len > r -> content_left) r -> len = (size_t) r -> content_left;
      r -> content_left -= (long) r -> len;
    }
    return true;
  }
  return true;
}
static int reader_raw_getc(Reader * r, App * app) {
  if (!reader_fill(r, app)) return -1;
  if (r -> pos >= r -> len) return -1;
  return (unsigned char) r -> buf[r -> pos++];
}
static int reader_getc(Reader * r, App * app) {
  if (!r -> chunked) {
    if (r -> has_cl && r -> content_left == 0 && r -> pos >= r -> len) return -1;
    return reader_raw_getc(r, app);
  }
  if (r -> chunk_done) return -1;
  if (r -> chunk_left == 0) {
    Buffer line;
    buf_init( & line);
    int c;
    bool any = false;
    while ((c = reader_raw_getc(r, app)) >= 0) {
      any = true;
      if (c == '\n') break;
      if (c != '\r') buf_append_c( & line, (char) c);
      if (line.len > 64) break;
    }
    if (!any) {
      buf_free( & line);
      return -1;
    }
    long sz = strtol(line.data ? line.data : "0", NULL, 16);
    buf_free( & line);
    if (sz == 0) {
      int c2;
      while ((c2 = reader_raw_getc(r, app)) >= 0) {
        if (c2 == '\n') break;
      }
      r -> chunk_done = true;
      return -1;
    }
    if (sz < 0) sz = 0;
    r -> chunk_left = (size_t) sz;
  }
  int c = reader_raw_getc(r, app);
  if (c < 0) return -1;
  r -> chunk_left--;
  if (r -> chunk_left == 0) {
    int c1 = reader_raw_getc(r, app);
    if (c1 == '\r') {
      int c2 = reader_raw_getc(r, app);
      (void) c2;
    }
  }
  return c;
}
static bool reader_read_headers(Reader * r, App * app) {
  Buffer hdr;
  buf_init( & hdr);
  int c;
  while ((c = reader_raw_getc(r, app)) >= 0) {
    buf_append_c( & hdr, (char) c);
    if (hdr.len > 16384) break;
    if (hdr.len >= 4 && memcmp(hdr.data + hdr.len - 4, "\r\n\r\n", 4) == 0) break;
    if (hdr.len >= 2 && memcmp(hdr.data + hdr.len - 2, "\n\n", 2) == 0) break;
  }
  if (hdr.len == 0) {
    buf_free( & hdr);
    return false;
  }
  char * te = strcasestr(hdr.data, "Transfer-Encoding: chunked");
  if (te) r -> chunked = true;
  char * cl = strcasestr(hdr.data, "Content-Length:");
  if (cl) {
    r -> content_left = strtol(cl + 15, NULL, 10);
    r -> has_cl = true;
  }
  buf_free( & hdr);
  return true;
}
static int tcp_connect(const char * host, int port) {
  char ps[16];
  snprintf(ps, sizeof ps, "%d", port);
  struct addrinfo hints;
  memset( & hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo * res = NULL;
  if (getaddrinfo(host, ps, & hints, & res) != 0) return -1;
  int fd = -1;
  for (struct addrinfo * ai = res; ai; ai = ai -> ai_next) {
    fd = socket(ai -> ai_family, ai -> ai_socktype, ai -> ai_protocol);
    if (fd < 0) continue;
    struct timeval tv;
    tv.tv_sec = 5;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, & tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, & tv, sizeof tv);
    if (connect(fd, ai -> ai_addr, ai -> ai_addrlen) == 0) break;
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (fd >= 0) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  }
  return fd;
}
static bool send_all(int fd,
  const char * data, size_t len) {
  size_t off = 0;
  while (off < len) {
    ssize_t n = write(fd, data + off, len - off);
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        fd_set wf;
        FD_ZERO( & wf);
        FD_SET(fd, & wf);
        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        select(fd + 1, NULL, & wf, NULL, & tv);
        continue;
      }
      if (errno == EINTR) continue;
      return false;
    }
    off += (size_t) n;
  }
  return true;
}
static bool ollama_chat(App * app, Buffer * out) {
  buf_clear(out);
  int fd = tcp_connect(app -> ollama.host, app -> ollama.port);
  if (fd < 0) {
    buf_append(out, "Connection failed. Is Ollama running? Start it, then check host and port.");
    return false;
  }
  Buffer body;
  buf_init( & body);
  buf_append( & body, "{\"model\":");
  append_json_escaped( & body, app -> ollama.model);
  buf_append( & body, ",\"messages\":[{\"role\":\"system\",\"content\":");
  append_json_escaped( & body, SYSTEM_PROMPT);
  buf_append( & body, "}");
  for (size_t i = 0; i < app -> hist.len; i++) {
    buf_append( & body, ",{\"role\":");
    append_json_escaped( & body, app -> hist.v[i].role);
    buf_append( & body, ",\"content\":");
    append_json_escaped( & body, app -> hist.v[i].content);
    buf_append( & body, "}");
  }
  buf_append( & body, "],\"stream\":true,\"options\":{\"temperature\":0.7,\"num_predict\":2048}}");
  Buffer req;
  buf_init( & req);
  char tmp[512];
  snprintf(tmp, sizeof tmp, "POST /api/chat HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", app -> ollama.host, app -> ollama.port, body.len);
  buf_append( & req, tmp);
  buf_append_n( & req, body.data, body.len);
  bool ok = send_all(fd, req.data, req.len);
  buf_free( & body);
  buf_free( & req);
  if (!ok) {
    close(fd);
    buf_append(out, "Failed to send request.");
    return false;
  }
  Reader r;
  memset( & r, 0, sizeof r);
  r.fd = fd;
  if (!reader_read_headers( & r, app)) {
    close(fd);
    buf_append(out, "No response from Ollama.");
    return false;
  }
  Buffer line;
  buf_init( & line);
  int c;

  while ((c = reader_getc( & r, app)) >= 0) {
    if (app -> cancel) break;
    if (c == '\n') {
      if (line.len > 0) {
        Buffer piece;
        buf_init( & piece);
        if (extract_string_field(line.data, line.len, "\"content\"", & piece)) {
          buf_append_n(out, piece.data, piece.len);
          render(app);
        }
        Buffer err;
        buf_init( & err);
        if (extract_string_field(line.data, line.len, "\"error\"", & err) && err.len > 0) {
          buf_append(out, "Error: ");
          buf_append_n(out, err.data, err.len);
        }
        buf_free( & err);
        buf_free( & piece);
        if (strstr(line.data, "\"done\":true") != NULL || strstr(line.data, "\"done\": true") != NULL) {
          buf_clear( & line);
          break;
        }
      }
      buf_clear( & line);
    } else if (c != '\r') {
      buf_append_c( & line, (char) c);
      if (line.len > 65536) buf_clear( & line);
    }
  }
  if (line.len > 0) {
    Buffer piece;
    buf_init( & piece);
    if (extract_string_field(line.data, line.len, "\"content\"", & piece)) buf_append_n(out, piece.data, piece.len);
    buf_free( & piece);
  }
  buf_free( & line);
  close(fd);
  return true;
}
static void append_wrapped_plain(Buffer * out,
  const char * s, size_t len, int width) {
  int col = 0;
  size_t i = 0;
  while (i < len) {
    if (s[i] == '\n') {
      buf_append_c(out, '\n');
      col = 0;
      i++;
      continue;
    }
    if (s[i] == '\t') {
      buf_append(out, "  ");
      col += 2;
      i++;
      continue;
    }
    size_t j = i;
    while (j < len && s[j] != ' ' && s[j] != '\n' && s[j] != '\t') j++;
    size_t wlen = j - i;
    if (wlen == 0) {
      i++;
      continue;
    }
    if (col + (int) wlen > width && col > 0) {
      buf_append_c(out, '\n');
      col = 0;
    }
    buf_append_n(out, s + i, wlen);
    col += (int) wlen;
    i = j;
    while (i < len && (s[i] == ' ' || s[i] == '\t')) {
      if (col < width) {
        buf_append_c(out, ' ');
        col++;
      }
      i++;
    }
  }
}
static void append_code_line(Buffer * out,
  const char * s, size_t len, int width) {
  size_t i = 0;
  int col = 0;
  while (i < len) {
    size_t chunk = (size_t) width - (size_t) col;
    if (chunk == 0) {
      buf_append_c(out, '\n');
      col = 0;
      chunk = (size_t) width;
    }
    if (i + chunk > len) chunk = len - i;
    append_highlighted(out, s + i, chunk);
    i += chunk;
    col += (int) chunk;
    if (i < len) {
      buf_append_c(out, '\n');
      col = 0;
    }
  }
}
static void append_rendered_content(Buffer * out,
  const char * content, int width) {
  bool in_code = false;
  char lang[32];
  lang[0] = '\0';
  const char * p = content;
  while ( * p) {
    const char * eol = strchr(p, '\n');
    size_t llen = eol ? (size_t)(eol - p) : strlen(p);
    size_t t = 0;
    while (t < llen && (p[t] == ' ' || p[t] == '\t')) t++;
    bool is_fence = (llen - t >= 3 && p[t] == '`' && p[t + 1] == '`' && p[t + 2] == '`');
    if (is_fence) {
      if (!in_code) {
        in_code = true;
        size_t li = 0;
        for (size_t k = t + 3; k < llen && li < sizeof lang - 1; k++) {
          if (p[k] == ' ' || p[k] == '\t') break;
          lang[li++] = p[k];
        }
        lang[li] = '\0';
        buf_append(out, C_DIM);
        buf_append(out, "```");
        if (lang[0]) buf_append(out, lang);
        buf_append(out, C_RESET);
        buf_append_c(out, '\n');
      } else {
        in_code = false;
        lang[0] = '\0';
        buf_append(out, C_DIM);
        buf_append(out, "```");
        buf_append(out, C_RESET);
        buf_append_c(out, '\n');
      }
    } else if (in_code) {
      if (llen == 0) buf_append_c(out, '\n');
      else append_code_line(out, p, llen, width);
      if (eol) buf_append_c(out, '\n');
    } else {
      if (llen == 0) buf_append_c(out, '\n');
      else {
        append_wrapped_plain(out, p, llen, width);
        if (eol) buf_append_c(out, '\n');
      }
    }
    if (!eol) break;
    p = eol + 1;
    if ( * p == '\0') break;
  }
}
static void render(App * app) {
  term_size( & app -> term);
  int rows = app -> term.rows;
  int cols = app -> term.cols;
  int width = cols - 4;
  if (width < 20) width = 20;
  Buffer all;
  buf_init( & all);
  for (size_t i = 0; i < app -> hist.len; i++) {
    bool is_user = strcmp(app -> hist.v[i].role, "user") == 0;
    if (is_user) {
      buf_append( & all, C_BOLD);
      buf_append( & all, C_CYAN);
      buf_append( & all, "You");
      buf_append( & all, C_RESET);
      buf_append_c( & all, '\n');
    } else {
      buf_append( & all, C_BOLD);
      buf_append( & all, C_GREEN);
      buf_append( & all, "Assistant");
      buf_append( & all, C_RESET);
      buf_append_c( & all, '\n');
    }
    append_rendered_content( & all, app -> hist.v[i].content, width);
    buf_append_c( & all, '\n');
  }
  if (app -> generating) {
    buf_append( & all, C_BOLD);
    buf_append( & all, C_GREEN);
    buf_append( & all, "Assistant");
    buf_append( & all, C_RESET);
    buf_append_c( & all, '\n');
    if (app -> response.len > 0) append_rendered_content( & all, app -> response.data ? app -> response.data : "", width);
    buf_append_c( & all, '\n');
  }
  int avail = rows - 7;
  if (avail < 1) avail = 1;
  const char * tail = all.data ? all.data : "";
  size_t tail_len = all.len;
  int lines = 0;
  size_t pos = tail_len;
  while (pos > 0 && lines < avail) {
    pos--;
    if (tail[pos] == '\n') lines++;
  }
  const char * show = tail + pos;
  size_t show_len = tail_len - pos;
  Buffer frame;
  buf_init( & frame);
  buf_append( & frame, "\x1b[H\x1b[2J");
  buf_append( & frame, C_BOLD);
  buf_append( & frame, C_WHITE);
  buf_append( & frame, "  Ollama Code");
  buf_append( & frame, C_RESET);
  buf_append( & frame, C_DIM);
  buf_append( & frame, "  ·  Ollama  ·  ");
  buf_append( & frame, app -> ollama.model);
  buf_append( & frame, C_RESET);
  int64_t remain = app -> wipe_deadline - now_ms();
  if (remain < 0) remain = 0;
  int secs = (int)(remain / 1000);
  char cnt[64];
  snprintf(cnt, sizeof cnt, "   wipe in %ds", secs);
  buf_append( & frame, C_YELLOW);
  buf_append( & frame, cnt);
  buf_append( & frame, C_RESET);
  if (app -> connected) {
    buf_append( & frame, C_GREEN);
    buf_append( & frame, "  ● online");
    buf_append( & frame, C_RESET);
  } else {
    buf_append( & frame, C_RED);
    buf_append( & frame, "  ● offline");
    buf_append( & frame, C_RESET);
  }
  buf_append_c( & frame, '\n');
  buf_append( & frame, C_DIM);
  for (int i = 0; i < cols - 2; i++) buf_append_c( & frame, '-');
  buf_append( & frame, C_RESET);
  buf_append_c( & frame, '\n');
  buf_append_n( & frame, show, show_len);
  for (int i = 0; i < avail - lines; i++) buf_append_c( & frame, '\n');
  buf_append( & frame, C_DIM);
  for (int i = 0; i < cols - 2; i++) buf_append_c( & frame, '-');
  buf_append( & frame, C_RESET);
  buf_append_c( & frame, '\n');
  buf_append( & frame, C_CYAN);
  buf_append( & frame, "❯ ");
  buf_append( & frame, C_RESET);
  const char * inp = app -> input.buf ? app -> input.buf : "";
  size_t inlen = app -> input.len;
  size_t cur = app -> input.cur;
  int maxin = cols - 6;
  if (maxin < 10) maxin = 10;
  size_t start = 0;
  if (cur > (size_t) maxin) start = cur - (size_t) maxin;
  size_t showin = inlen - start;
  if (showin > (size_t) maxin) showin = (size_t) maxin;
  buf_append_n( & frame, inp + start, showin);
  buf_append_c( & frame, '\n');
  buf_append( & frame, C_DIM);
  for (int i = 0; i < cols - 2; i++) buf_append_c( & frame, '-');
  buf_append( & frame, C_RESET);
  buf_append_c( & frame, '\n');
  if (app -> generating) {
    static
    const char * spin[] = {
      "⠋",
      "⠙",
      "⠹",
      "⠸",
      "⠼",
      "⠴",
      "⠦",
      "⠧",
      "⠇",
      "⠏"
    };
    int idx = (int)((now_ms() / 100) % 10);
    buf_append( & frame, C_YELLOW);
    buf_append( & frame, spin[idx]);
    buf_append( & frame, C_RESET);
    buf_append( & frame, " generating · Esc to cancel · Ctrl+C quit");
  } else if (app -> notice[0]) {
    buf_append( & frame, C_YELLOW);
    buf_append( & frame, app -> notice);
    buf_append( & frame, C_RESET);
  } else {
    buf_append( & frame, C_DIM);
    buf_append( & frame, "Enter send · Ctrl+L clear · Ctrl+U clear line · Up history · memory wipes every 60s");
    buf_append( & frame, C_RESET);
  }
  buf_append_c( & frame, '\n');
  size_t outn = 0;
  while (outn < frame.len) {
    ssize_t w = write(STDOUT_FILENO, frame.data + outn, frame.len - outn);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    outn += (size_t) w;
  }
  int cursor_row = rows - 3;
  int cursor_col = 4 + (int)(cur - start);
  if (cursor_col < 4) cursor_col = 4;
  if (cursor_col > cols - 1) cursor_col = cols - 1;
  char esc[32];
  snprintf(esc, sizeof esc, "\x1b[%d;%dH", cursor_row, cursor_col);
  ssize_t w2 = write(STDOUT_FILENO, esc, strlen(esc));
  (void) w2;
  buf_free( & frame);
  buf_free( & all);
}
static void do_wipe(App * app) {
  hist_wipe( & app -> hist);
  buf_clear( & app -> response);
  input_clear( & app -> input);
  for (size_t i = 0; i < app -> input_hist_len; i++) {
    if (app -> input_hist[i]) {
      secure_wipe(app -> input_hist[i], strlen(app -> input_hist[i]));
      free(app -> input_hist[i]);
      app -> input_hist[i] = NULL;
    }
  }
  app -> input_hist_len = 0;
  app -> input_hist_pos = 0;

  snprintf(app -> notice, sizeof app -> notice, "Memory wiped · logs cleared");
  app -> wipe_deadline = now_ms() + g_wipe_ms;

}
static void push_input_hist(App * app,
  const char * s) {
  if (!s || !s[0]) return;
  if (app -> input_hist_len > 0 && strcmp(app -> input_hist[app -> input_hist_len - 1], s) == 0) return;
  if (app -> input_hist_len >= 64) {
    secure_wipe(app -> input_hist[0], strlen(app -> input_hist[0]));
    free(app -> input_hist[0]);
    memmove( & app -> input_hist[0], & app -> input_hist[1], 63 * sizeof(char * ));
    app -> input_hist_len = 63;
  }
  app -> input_hist[app -> input_hist_len++] = xstrdup(s);
  app -> input_hist_pos = app -> input_hist_len;
}
static bool check_conn(App * app) {
  int fd = tcp_connect(app -> ollama.host, app -> ollama.port);
  if (fd < 0) return false;
  close(fd);
  return true;
}
static void print_help(const char * prog) {
  printf("Usage: %s [--model MODEL] [--host HOST] [--port PORT] [--wipe SECONDS]\n", prog);
  printf("  Default model: %s\n", DEFAULT_MODEL);
  printf("  Env: OLLAMA_MODEL OLLAMA_HOST OLLAMA_PORT\n");
  printf("  Memory and logs wipe every 60 seconds by default.\n");
  printf("  Keys: Enter send, Esc cancel, Ctrl+C quit, Ctrl+L clear, Ctrl+U clear line\n");
}
static int session(int argc, char ** argv) {
  App app;
  memset( & app, 0, sizeof app);
  buf_init( & app.response);
  buf_init( & app.frame);
  hist_init( & app.hist);
  input_init( & app.input);
  snprintf(app.ollama.host, sizeof app.ollama.host, "%s", DEFAULT_HOST);
  app.ollama.port = DEFAULT_PORT;
  snprintf(app.ollama.model, sizeof app.ollama.model, "%s", DEFAULT_MODEL);
  const char * envm = getenv("OLLAMA_MODEL");
  if (envm && envm[0]) snprintf(app.ollama.model, sizeof app.ollama.model, "%s", envm);
  const char * envh = getenv("OLLAMA_HOST");
  if (envh && envh[0]) snprintf(app.ollama.host, sizeof app.ollama.host, "%s", envh);
  const char * envp = getenv("OLLAMA_PORT");
  if (envp && envp[0]) app.ollama.port = atoi(envp);
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) snprintf(app.ollama.model, sizeof app.ollama.model, "%s", argv[++i]);
    else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) snprintf(app.ollama.host, sizeof app.ollama.host, "%s", argv[++i]);
    else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) app.ollama.port = atoi(argv[++i]);
    else if (strcmp(argv[i], "--wipe") == 0 && i + 1 < argc) {
      int s = atoi(argv[++i]);
      if (s > 0) g_wipe_ms = (int64_t) s * 1000;
    } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
      print_help(argv[0]);
      return 0;
    } else if (argv[i][0] != '-') snprintf(app.ollama.model, sizeof app.ollama.model, "%s", argv[i]);
  }
  term_init( & app.term);
  term_size( & app.term);
  app.wipe_deadline = now_ms() + g_wipe_ms;

  app.connected = check_conn( & app);
  if (!app.connected) snprintf(app.notice, sizeof app.notice, "Ollama not reachable at %s:%d", app.ollama.host, app.ollama.port);
  ssize_t aw = write(STDOUT_FILENO, "\x1b[?1049h", 8);
  (void) aw;
  render( & app);
  bool quit = false;
  while (!quit && !app.quit) {

    if (g_winch) term_size( & app.term);
    render( & app);
    fd_set rf;
    FD_ZERO( & rf);
    FD_SET(STDIN_FILENO, & rf);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 100000;
    int s = select(STDIN_FILENO + 1, & rf, NULL, NULL, & tv);
    if (s < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (s == 0) continue;
    char kb[4096];
    ssize_t n = read(STDIN_FILENO, kb, sizeof kb);
    if (n <= 0) break;
    for (ssize_t k = 0; k < n; k++) {
      unsigned char c = (unsigned char) kb[k];
      if (c == 27) {
        if (k + 2 < n && kb[k + 1] == '[') {
          char a = kb[k + 2];
          k += 2;
          if (a == 'A') {
            if (app.input_hist_pos > 0) {
              app.input_hist_pos--;
              input_clear( & app.input);
              const char * h = app.input_hist[app.input_hist_pos];
              input_reserve( & app.input, strlen(h) + 1);
              memcpy(app.input.buf, h, strlen(h) + 1);
              app.input.len = strlen(h);
              app.input.cur = app.input.len;
            }
          } else if (a == 'B') {
            if (app.input_hist_pos < app.input_hist_len) {
              app.input_hist_pos++;
              input_clear( & app.input);
              if (app.input_hist_pos < app.input_hist_len) {
                const char * h = app.input_hist[app.input_hist_pos];
                input_reserve( & app.input, strlen(h) + 1);
                memcpy(app.input.buf, h, strlen(h) + 1);
                app.input.len = strlen(h);
                app.input.cur = app.input.len;
              }
            }
          } else if (a == 'C') {
            if (app.input.cur < app.input.len) app.input.cur++;
          } else if (a == 'D') {
            if (app.input.cur > 0) app.input.cur--;
          } else if (a == 'H') app.input.cur = 0;
          else if (a == 'F') app.input.cur = app.input.len;
          else if (a == '3') input_delete( & app.input);
        } else if (app.generating) app.cancel = true;
        continue;
      }
      if (c == '\r' || c == '\n') {
        if (app.generating) continue;
        char * text = input_take( & app.input);
        size_t tl = strlen(text);
        while (tl > 0 && (text[tl - 1] == ' ' || text[tl - 1] == '\t' || text[tl - 1] == '\r' || text[tl - 1] == '\n')) text[--tl] = '\0';
        if (tl == 0) {
          free(text);
          continue;
        }
        push_input_hist( & app, text);
        hist_add( & app.hist, "user", text);
        free(text);
        app.notice[0] = '\0';
        app.cancel = false;
        app.generating = true;
        buf_clear( & app.response);
        render( & app);
        bool ok = ollama_chat( & app, & app.response);
        app.generating = false;
        app.connected = ok;
        if (app.response.len > 0) {
          char * resp = xstrdup(app.response.data ? app.response.data : "");
          hist_add( & app.hist, "assistant", resp);
          free(resp);
        }
        buf_clear( & app.response);

        continue;
      }
      if (c == 3 || c == 4) {
        quit = true;
        break;
      }
      if (c == 12) {
        hist_wipe( & app.hist);
        buf_clear( & app.response);
        input_clear( & app.input);
        snprintf(app.notice, sizeof app.notice, "Cleared");
        continue;
      }
      if (c == 21) {
        input_clear( & app.input);
        continue;
      }
      if (c == 11) {
        if (app.input.buf) {
          app.input.len = app.input.cur;
          app.input.buf[app.input.len] = '\0';
        }
        continue;
      }
      if (c == 1) {
        app.input.cur = 0;
        continue;
      }
      if (c == 5) {
        app.input.cur = app.input.len;
        continue;
      }
      if (c == 127 || c == 8) {
        input_backspace( & app.input);
        continue;
      }
      if (c >= 32) {
        input_insert( & app.input, (char) c);
        continue;
      }
    }
  }
  do_wipe( & app);
  ssize_t bw = write(STDOUT_FILENO, "\x1b[?1049l", 8);
  (void) bw;
  term_restore( & app.term);
  hist_free( & app.hist);
  input_free( & app.input);
  buf_free( & app.response);
  buf_free( & app.frame);

  return 0;
}

static volatile sig_atomic_t expired, stopped;
static void supervise(int sig) {
  if (sig == SIGALRM) expired = 1;
  else stopped = 1;
}
int main(int argc, char ** argv) {
  unsigned seconds = 60;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
      print_help(argv[0]);
      return 0;
    }
    if (!strcmp(argv[i], "--wipe") && i + 1 < argc) {
      int n = atoi(argv[++i]);
      if (n > 0) seconds = (unsigned) n;
    }
  }
  struct termios saved;
  if (!isatty(1) || tcgetattr(0, & saved)) {
    fputs("An interactive terminal is required.\n", stderr);
    return 1;
  }
  struct rlimit limit = {
    0,
    0
  };
  setrlimit(RLIMIT_CORE, & limit);
  struct sigaction sa = {
    0
  };
  sa.sa_handler = supervise;
  sigaction(SIGALRM, & sa, NULL);
  sigaction(SIGTERM, & sa, NULL);
  sigaction(SIGHUP, & sa, NULL);
  sigaction(SIGINT, & sa, NULL);
  sigset_t mask, old;
  sigemptyset( & mask);
  int signals[] = {
    SIGALRM,
    SIGTERM,
    SIGHUP,
    SIGINT,
    SIGCHLD
  };
  for (size_t i = 0; i < 5; i++) sigaddset( & mask, signals[i]);
  sigprocmask(SIG_BLOCK, & mask, & old);
  for (;;) {
    pid_t child = fork();
    if (child < 0) return 1;
    if (!child) {
      sigprocmask(SIG_SETMASK, & old, NULL);
      signal(SIGPIPE, SIG_IGN);
      return session(argc, argv);
    }
    alarm(seconds);
    int status = 0;
    while (!expired && !stopped && waitpid(child, & status, WNOHANG) == 0) {
      int sig = sigwaitinfo( & mask, NULL);
      if (sig > 0 && sig != SIGCHLD) supervise(sig);
    }
    alarm(0);
    if (expired || stopped) {
      kill(child, SIGKILL);
      waitpid(child, & status, 0);
    }
    tcsetattr(0, TCSAFLUSH, & saved);
    if (expired || stopped || WIFSIGNALED(status)) {
      const char reset[] = "\x1b[0m\x1b[2J\x1b[H\x1b[?1049l";
      (void) write(1, reset, sizeof reset - 1);
    }
    if (!expired || stopped) return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    expired = 0;
  }
}
