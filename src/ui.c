#include "app.h"
#include <wchar.h>
volatile sig_atomic_t g_winch = 0;
static bool kw_eq(const char *s, size_t n, const char *k) {
  return strlen(k) == n && memcmp(s, k, n) == 0;
}
static bool is_keyword(const char *s, size_t n) {
  if (n == 0)
    return false;
  char c = s[0];
  if (c == 'a') {
    if (kw_eq(s, n, "abstract"))
      return true;
    if (kw_eq(s, n, "as"))
      return true;
    if (kw_eq(s, n, "asm"))
      return true;
    if (kw_eq(s, n, "auto"))
      return true;
    if (kw_eq(s, n, "await"))
      return true;
    if (kw_eq(s, n, "and"))
      return true;
  }
  if (c == 'b') {
    if (kw_eq(s, n, "base"))
      return true;
    if (kw_eq(s, n, "bool"))
      return true;
    if (kw_eq(s, n, "boolean"))
      return true;
    if (kw_eq(s, n, "break"))
      return true;
    if (kw_eq(s, n, "byte"))
      return true;
  }
  if (c == 'c') {
    if (kw_eq(s, n, "case"))
      return true;
    if (kw_eq(s, n, "catch"))
      return true;
    if (kw_eq(s, n, "char"))
      return true;
    if (kw_eq(s, n, "class"))
      return true;
    if (kw_eq(s, n, "const"))
      return true;
    if (kw_eq(s, n, "constexpr"))
      return true;
    if (kw_eq(s, n, "continue"))
      return true;
  }
  if (c == 'd') {
    if (kw_eq(s, n, "decltype"))
      return true;
    if (kw_eq(s, n, "default"))
      return true;
    if (kw_eq(s, n, "defer"))
      return true;
    if (kw_eq(s, n, "delete"))
      return true;
    if (kw_eq(s, n, "do"))
      return true;
    if (kw_eq(s, n, "double"))
      return true;
  }
  if (c == 'e') {
    if (kw_eq(s, n, "else"))
      return true;
    if (kw_eq(s, n, "enum"))
      return true;
    if (kw_eq(s, n, "explicit"))
      return true;
    if (kw_eq(s, n, "export"))
      return true;
    if (kw_eq(s, n, "extends"))
      return true;
    if (kw_eq(s, n, "extern"))
      return true;
  }
  if (c == 'f') {
    if (kw_eq(s, n, "false"))
      return true;
    if (kw_eq(s, n, "final"))
      return true;
    if (kw_eq(s, n, "finally"))
      return true;
    if (kw_eq(s, n, "float"))
      return true;
    if (kw_eq(s, n, "for"))
      return true;
    if (kw_eq(s, n, "foreach"))
      return true;
    if (kw_eq(s, n, "friend"))
      return true;
    if (kw_eq(s, n, "from"))
      return true;
    if (kw_eq(s, n, "func"))
      return true;
    if (kw_eq(s, n, "function"))
      return true;
  }
  if (c == 'g') {
    if (kw_eq(s, n, "go"))
      return true;
    if (kw_eq(s, n, "goto"))
      return true;
  }
  if (c == 'i') {
    if (kw_eq(s, n, "if"))
      return true;
    if (kw_eq(s, n, "import"))
      return true;
    if (kw_eq(s, n, "in"))
      return true;
    if (kw_eq(s, n, "inline"))
      return true;
    if (kw_eq(s, n, "instanceof"))
      return true;
    if (kw_eq(s, n, "int"))
      return true;
    if (kw_eq(s, n, "interface"))
      return true;
    if (kw_eq(s, n, "is"))
      return true;
  }
  if (c == 'l') {
    if (kw_eq(s, n, "lambda"))
      return true;
    if (kw_eq(s, n, "let"))
      return true;
    if (kw_eq(s, n, "long"))
      return true;
  }
  if (c == 'm') {
    if (kw_eq(s, n, "mutable"))
      return true;
  }
  if (c == 'n') {
    if (kw_eq(s, n, "namespace"))
      return true;
    if (kw_eq(s, n, "new"))
      return true;
    if (kw_eq(s, n, "nil"))
      return true;
    if (kw_eq(s, n, "none"))
      return true;
    if (kw_eq(s, n, "not"))
      return true;
    if (kw_eq(s, n, "null"))
      return true;
    if (kw_eq(s, n, "nullptr"))
      return true;
  }
  if (c == 'o') {
    if (kw_eq(s, n, "of"))
      return true;
    if (kw_eq(s, n, "or"))
      return true;
  }
  if (c == 'p') {
    if (kw_eq(s, n, "package"))
      return true;
    if (kw_eq(s, n, "private"))
      return true;
    if (kw_eq(s, n, "protected"))
      return true;
    if (kw_eq(s, n, "public"))
      return true;
  }
  if (c == 'r') {
    if (kw_eq(s, n, "raise"))
      return true;
    if (kw_eq(s, n, "return"))
      return true;
  }
  if (c == 's') {
    if (kw_eq(s, n, "short"))
      return true;
    if (kw_eq(s, n, "signed"))
      return true;
    if (kw_eq(s, n, "sizeof"))
      return true;
    if (kw_eq(s, n, "static"))
      return true;
    if (kw_eq(s, n, "struct"))
      return true;
    if (kw_eq(s, n, "super"))
      return true;
    if (kw_eq(s, n, "switch"))
      return true;
    if (kw_eq(s, n, "synchronized"))
      return true;
  }
  if (c == 't') {
    if (kw_eq(s, n, "template"))
      return true;
    if (kw_eq(s, n, "this"))
      return true;
    if (kw_eq(s, n, "throw"))
      return true;
    if (kw_eq(s, n, "throws"))
      return true;
    if (kw_eq(s, n, "true"))
      return true;
    if (kw_eq(s, n, "try"))
      return true;
    if (kw_eq(s, n, "typedef"))
      return true;
    if (kw_eq(s, n, "type"))
      return true;
    if (kw_eq(s, n, "typeof"))
      return true;
  }
  if (c == 'u') {
    if (kw_eq(s, n, "union"))
      return true;
    if (kw_eq(s, n, "unsigned"))
      return true;
    if (kw_eq(s, n, "using"))
      return true;
  }
  if (c == 'v') {
    if (kw_eq(s, n, "var"))
      return true;
    if (kw_eq(s, n, "virtual"))
      return true;
    if (kw_eq(s, n, "void"))
      return true;
    if (kw_eq(s, n, "volatile"))
      return true;
  }
  if (c == 'w') {
    if (kw_eq(s, n, "while"))
      return true;
    if (kw_eq(s, n, "with"))
      return true;
  }
  if (c == 'y') {
    if (kw_eq(s, n, "yield"))
      return true;
  }
  return false;
}
static void append_highlighted(Buffer *out, const char *line, size_t len) {
  size_t i = 0;
  while (i < len) {
    char c = line[i];
    if (c == '"' || c == '\'') {
      char q = c;
      size_t j = i + 1;
      while (j < len && line[j] != q) {
        if (line[j] == '\\' && j + 1 < len)
          j++;
        j++;
      }
      if (j < len)
        j++;
      buf_append(out, C_GREEN);
      buf_append_n(out, line + i, j - i);
      buf_append(out, T_SURFACE);
      i = j;
      continue;
    }
    if (c == '/' && i + 1 < len && line[i + 1] == '/') {
      buf_append(out, C_DIM);
      buf_append_n(out, line + i, len - i);
      buf_append(out, T_SURFACE);
      break;
    }
    if (c == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t')) {
      buf_append(out, C_MAGENTA);
      buf_append_n(out, line + i, len - i);
      buf_append(out, T_SURFACE);
      break;
    }
    if (isdigit((unsigned char)c)) {
      size_t j = i;
      while (j < len && (isalnum((unsigned char)line[j]) || line[j] == '.' || line[j] == '_'))
        j++;
      buf_append(out, C_YELLOW);
      buf_append_n(out, line + i, j - i);
      buf_append(out, T_SURFACE);
      i = j;
      continue;
    }
    if (isalpha((unsigned char)c) || c == '_' || c == '$') {
      size_t j = i;
      while (j < len && (isalnum((unsigned char)line[j]) || line[j] == '_' || line[j] == '$'))
        j++;
      size_t wlen = j - i;
      if (is_keyword(line + i, wlen)) {
        buf_append(out, C_BOLD);
        buf_append(out, C_CYAN);
        buf_append_n(out, line + i, wlen);
        buf_append(out, T_SURFACE);
      } else if (wlen > 0 && line[i] >= 'A' && line[i] <= 'Z') {
        buf_append(out, C_MAGENTA);
        buf_append_n(out, line + i, wlen);
        buf_append(out, T_SURFACE);
      } else
        buf_append_n(out, line + i, wlen);
      i = j;
      continue;
    }
    buf_append_c(out, c);
    i++;
  }
}
static void on_winch(int sig) {
  (void)sig;
  g_winch = 1;
}
void term_init(Term *t) {
  memset(t, 0, sizeof *t);
  t->rows = 24;
  t->cols = 80;
  if (tcgetattr(STDIN_FILENO, &t->orig) != 0)
    return;
  struct termios raw = t->orig;
  raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
  raw.c_oflag |= OPOST | ONLCR;
  raw.c_cflag |= (CS8);
  raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
    return;
  t->active = true;
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_winch;
  sigaction(SIGWINCH, &sa, NULL);
}
void term_restore(Term *t) {
  if (t->active)
    tcsetattr(STDIN_FILENO, TCSANOW, &t->orig);
  t->active = false;
}
void term_size(Term *t) {
  struct winsize ws;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 10 && ws.ws_row > 5) {
    t->cols = ws.ws_col;
    t->rows = ws.ws_row;
  }
  g_winch = 0;
}
static size_t run(const char *p, size_t n, char c) {
  size_t k = 0;
  while (k < n && p[k] == c)
    k++;
  return k;
}

static size_t closing(const char *s, size_t n, char c, size_t count) {
  for (size_t i = 0; i < n;) {
    if (c != '`' && s[i] == '\\' && i + 1 < n) {
      i += 2;
      continue;
    }
    if (s[i] != c) {
      i++;
      continue;
    }
    size_t k = run(s + i, n - i, c);
    if (k == count && (c == '`' || (i && !isspace((unsigned char)s[i - 1]))))
      return i;
    i += k;
  }
  return n;
}

static void inline_md(Buffer *b, const char *s, size_t n, const char *base) {
  for (size_t i = 0; i < n;) {
    char c = s[i];
    if (c == '\\' && i + 1 < n && strchr("*_`#\\", s[i + 1])) {
      buf_append_c(b, s[i + 1]);
      i += 2;
      continue;
    }
    if (c != '`' && c != '*' && c != '_') {
      buf_append_c(b, c);
      i++;
      continue;
    }
    size_t k = run(s + i, n - i, c), j = i + k;
    bool eligible = c == '`' || (k <= 3 && j < n && !isspace((unsigned char)s[j]) &&
                                 !(c == '_' && i && isalnum((unsigned char)s[i - 1])));
    size_t span = eligible ? closing(s + j, n - j, c, k) : n - j;
    if (span == n - j) {
      buf_append_n(b, s + i, k);
      i = j;
      continue;
    }
    buf_append(b, c == '`' ? T_GOLD : k == 1 ? "\033[3m" : k == 2 ? C_BOLD : "\033[1;3m");
    buf_append_n(b, s + j, span);
    buf_append(b, T_SURFACE);
    buf_append(b, base);
    i = j + span + k;
  }
}

static size_t glyph(const char *s, size_t len, int *cells) {
  mbstate_t state = {0};
  wchar_t wc;
  size_t n = mbrtowc(&wc, s, len, &state);
  if (n == (size_t)-1 || n == (size_t)-2 || !n) {
    *cells = 1;
    return 1;
  }
  *cells = wcwidth(wc);
  if (*cells < 0)
    *cells = 1;
  return n;
}

static void wrap_styled(Buffer *out, Buffer *line, int width, bool code) {
  const char *s = line->data;
  size_t n = line->len;
  int col = 0;
  Buffer active;
  buf_init(&active);
  if (code)
    buf_append(out, T_LINE "│ " T_SURFACE);
  for (size_t i = 0; i < n;) {
    if (s[i] == '\033') {
      size_t j = i;
      while (j < n && s[j] != 'm')
        j++;
      if (j == n)
        break;
      j++;
      if (j - i == strlen(T_SURFACE) && !memcmp(s + i, T_SURFACE, j - i))
        buf_clear(&active);
      else
        buf_append_n(&active, s + i, j - i);
      buf_append_n(out, s + i, j - i);
      i = j;
      continue;
    }
    int cells;
    size_t k = glyph(s + i, n - i, &cells);
    if (cells && col + cells > width) {
      buf_append(out, T_SURFACE "\n");
      if (code)
        buf_append(out, T_LINE "│ " T_SURFACE);
      buf_append_n(out, active.data, active.len);
      col = 0;
    }
    buf_append_n(out, s + i, k);
    col += cells;
    i += k;
  }
  buf_append(out, T_SURFACE);
  buf_free(&active);
}

void render_markdown(Buffer *out, const char *text, int width, bool markdown) {
  char fence = 0;
  size_t fence_len = 0;
  Buffer clean, line;
  buf_init(&clean);
  buf_init(&line);
  for (const char *p = text; *p;) {
    const char *end = strchr(p, '\n');
    size_t n = end ? (size_t)(end - p) : strlen(p);
    buf_clear(&clean);
    buf_clear(&line);
    for (size_t i = 0; i < n; i++) {
      unsigned char c = p[i];
      if (c == '\t')
        buf_append(&clean, "    ");
      else if (c < 32 || c == 127) {
        if (c != '\r' || i + 1 < n)
          buf_append_c(&clean, '?');
      } else
        buf_append_c(&clean, c);
    }
    const char *s = clean.data ? clean.data : "";
    n = clean.len;
    size_t ind = run(s, n, ' '),
           m = ind < n && strchr("`~", s[ind]) ? run(s + ind, n - ind, s[ind]) : 0;
    bool block = fence != 0;
    if (markdown && ind <= 3 && m >= 3 &&
        (!fence || (s[ind] == fence && m >= fence_len &&
                    ind + m + run(s + ind + m, n - ind - m, ' ') == n))) {
      if (fence) {
        buf_append(&line, T_LINE "╰─");
        fence = 0;
      } else {
        fence = s[ind];
        fence_len = m;
        size_t j = ind + m;
        while (j < n && s[j] == ' ')
          j++;
        size_t lang = 0;
        while (j + lang < n &&
               (isalnum((unsigned char)s[j + lang]) || strchr("_+.-#", s[j + lang])))
          lang++;
        buf_append(&line, T_LINE "╭─ " T_MINT);
        if (lang)
          buf_append_n(&line, s + j, lang);
        else
          buf_append(&line, "code");
      }
      block = false;
    } else if (block)
      append_highlighted(&line, s, n);
    else if (markdown) {
      size_t h = ind <= 3 ? run(s + ind, n - ind, '#') : 0;
      bool heading = h && h <= 6 && (ind + h == n || s[ind + h] == ' ');
      const char *base = heading ? T_MINT C_BOLD : T_TEXT;
      buf_append(&line, base);
      size_t j = heading ? ind + h : 0;
      if (heading)
        while (j < n && s[j] == ' ')
          j++;
      if (!heading && ind + 1 < n && strchr("*-+", s[ind]) && s[ind + 1] == ' ') {
        buf_append_n(&line, s, ind);
        buf_append(&line, "• ");
        j = ind + 2;
      }
      inline_md(&line, s + j, n - j, base);
    } else
      buf_append_n(&line, s, n);
    wrap_styled(out, &line, width > (block ? 2 : 0) ? width - (block ? 2 : 0) : 1, block);
    if (!end)
      break;
    buf_append_c(out, '\n');
    p = end + 1;
  }
  buf_free(&line);
  buf_free(&clean);
}
static void at(Buffer *b, int row, int col, const char *s) {
  char seq[40];
  snprintf(seq, sizeof seq, "\033[%d;%dH", row, col);
  buf_append(b, seq);
  buf_append(b, s);
}

static void rule(Buffer *b, int y, int x, int n) {
  at(b, y, x, T_LINE);
  for (int i = 0; i < n; i++)
    buf_append(b, "─");
}

static void caption(Buffer *b, int y, int x, const char *label, const char *value, int n) {
  at(b, y, x, T_MUTED);
  buf_append(b, label);
  at(b, y + 1, x, T_TEXT);
  buf_append_n(b, value, strnlen(value, n > 0 ? (size_t)n : 0));
}

void render(App *app) {
  if (web_mode) {
    web_publish(app);
    return;
  }
  if (app->debug_web)
    return;
  term_size(&app->term);
  int rows = app->term.rows;
  int cols = app->term.cols;
  int width = cols - 7;
  if (width < 4)
    width = 4;
  Buffer all;
  buf_init(&all);
  for (size_t i = 0; i < app->hist.len; i++) {
    if (app->hist.v[i].hidden)
      continue;
    bool is_user = strcmp(app->hist.v[i].role, "user") == 0;
    if (is_user) {
      buf_append(&all, C_BOLD);
      buf_append(&all, C_CYAN);
      buf_append(&all, "▸  You");
      buf_append(&all, T_SURFACE);
      buf_append_c(&all, '\n');
    } else {
      buf_append(&all, C_BOLD);
      buf_append(&all, C_GREEN);
      buf_append(&all, "◆  Assistant");
      buf_append(&all, T_SURFACE);
      buf_append_c(&all, '\n');
    }
    render_markdown(&all, app->hist.v[i].content, width, !is_user);
    if (app->hist.v[i].stats[0]) {
      buf_append(&all, "\n" T_MUTED);
      buf_append(&all, app->hist.v[i].stats);
      buf_append(&all, T_SURFACE);
    }
    buf_append_c(&all, '\n');
  }
  if (app->lookup_request) {
    char status[100];
    snprintf(status, sizeof status, "Constructing first search term.... %.1fs\n",
             (now_ms() - app->started_ms) / 1000.0);
    buf_append(&all, T_MINT);
    buf_append(&all, status);
    buf_append(&all, T_SURFACE);
  }
  if (!strcmp(app->notice, "Searching the web..."))
    buf_append(&all, T_MINT "Searching the web...\n" T_SURFACE);
  if (app->generating) {
    buf_append(&all, C_BOLD);
    buf_append(&all, C_GREEN);
    buf_append(&all, "◆  Assistant");
    buf_append(&all, T_SURFACE);
    buf_append_c(&all, '\n');
    if (app->response.len > 0)
      render_markdown(&all, app->response.data ? app->response.data : "", width, true);
    else
      buf_append(
          &all,
          app->search_answer ? "Web evidence received · writing your answer…"
          : app->thinking    ? "Thinking · waiting for final answer…"
          : app->provider
              ? "Waiting for provider…"
              : "Waiting for Ollama · first reply may take longer while the model loads…");
    buf_append_c(&all, '\n');
  }
  Buffer frame;
  buf_init(&frame);
  buf_append(&frame, "\033[?25l\033[?7l" T_SURFACE "\033[2J");
  int pad = cols >= 55 ? 4 : 2;
  const char *server = app->provider  ? provider_name(app->provider)
                       : private_port ? "private server"
#if defined(NIX_WINDOWS)
                       : service_port ? "existing local server"
#else
                       : service_port ? "systemd (service logging)"
#endif
                                      : "external server";
  int64_t remain = app->wipe_deadline - now_ms();
  char timer[48];
  snprintf(timer, sizeof timer, "RESET  %llds",
           (long long)(remain > 0 ? (remain + 999) / 1000 : 0));
  at(&frame, 1, 1, T_BAR "\033[2K");
  at(&frame, 1, pad, T_BADGE " N ");
  buf_append(&frame, T_BAR C_BOLD "  Nix-AI");
  if (cols >= 56) {
    buf_append(&frame, T_BAR "   /   ");
    const char *root = workspace_path(), *part = strrchr(root, '/');
    if (part && part[1])
      root = part + 1;
    for (int i = 0; root[i] && i < cols - 40; i++)
      buf_append_c(&frame, root[i] >= 32 && root[i] < 127 ? root[i] : '?');
  }
  if (cols >= 35) {
    at(&frame, 1, cols - 12, T_BAR);
    buf_append(&frame, app->provider    ? T_GOLD "◆ hosted"
                       : app->connected ? T_MINT "● online"
                                        : T_GOLD "○ offline");
  }
  at(&frame, 2, pad, T_SURFACE T_MUTED);
  buf_append_n(&frame, server, strnlen(server, (size_t)(cols - pad)));
  if (cols >= 50) {
    at(&frame, 2, cols - 16, T_MUTED);
    buf_append(&frame, app->wipe_deadline ? timer : "RAM ONLY");
  }
  int first = 4, last = rows - 6;
  if (!all.len && last - first >= 7 && cols >= 48) {
    int y = first + (last - first - 7) / 2;
    int x = (cols > 74 ? (cols - 67) / 2 : pad);
    const char *mark[] = {"██▌     ██", "███▌    ██", "██ ██   ██",
                          "██  ██  ██", "██   ▝████", "██    ▝███"};
    for (int i = 0; i < 6; i++)
      at(&frame, y + i, x, i < 3 ? T_MINT : T_TEAL), buf_append(&frame, mark[i]);
    at(&frame, y, x + 14, T_MUTED "N I X   /   A I");
    at(&frame, y + 2, x + 14, T_TEXT C_BOLD "Your local workbench.");
    at(&frame, y + 3, x + 14, T_MUTED "Ask, build, review.");
    at(&frame, y + 5, x + 14, T_MINT "◆");
    buf_append(&frame, T_MUTED "  Actions require approval");
    if (last >= y + 9) {
      rule(&frame, y + 7, x, cols - x - pad > 66 ? 66 : cols - x - pad);
      caption(&frame, y + 8, x, "MODEL", app->ollama.model, cols >= 70 ? 29 : cols - x - pad);
      if (cols >= 70)
        caption(&frame, y + 8, x + 36, "CLIENT HISTORY", "Memory only", 18);
    }
  } else if (all.len && last >= first) {
    size_t end = all.len;
    while (end && all.data[end - 1] == '\n')
      end--;
    size_t lines = end ? 1 : 0;
    for (size_t i = 0; i < end; i++)
      if (all.data[i] == '\n')
        lines++;
    size_t height = (size_t)(last - first + 1), limit = lines > height ? lines - height : 0;
    if (app->scroll > limit)
      app->scroll = limit;
    for (size_t i = 0; i < app->scroll; i++) {
      while (end && all.data[end - 1] != '\n')
        end--;
      if (end)
        end--;
    }
    size_t start = end;
    int slots = last - first + 1;
    while (start && slots) {
      if (all.data[start - 1] == '\n' && !--slots)
        break;
      start--;
    }
    int y = first;
    while (start < end && y <= last) {
      size_t next = start;
      while (next < end && all.data[next] != '\n')
        next++;
      at(&frame, y++, pad, T_TEXT);
      buf_append_n(&frame, all.data + start, next - start);
      start = next + 1;
    }
  } else if (last >= first)
    at(&frame, first, pad, T_MINT "◆ " T_TEXT "Ready.");
  int top = rows - 4, edit = rows - 3;
  rule(&frame, top, pad, cols - 2 * pad + 1);
  at(&frame, top, pad, T_MINT "╭─ " T_MUTED "PROMPT " T_LINE "─");
  if (cols >= 46) {
    int w = cols / 3;
    int n = (int)strnlen(app->ollama.model, (size_t)w);
    at(&frame, top, cols - pad - n - 2, T_MUTED " ");
    buf_append_n(&frame, app->ollama.model, n);
    buf_append(&frame, " ");
  }
  at(&frame, edit, pad, T_MINT "│ › " T_TEXT);
  int maxin = cols - 2 * pad - 4;
  if (maxin < 1)
    maxin = 1;
  size_t cur = app->input.cur, start = cur > (size_t)maxin ? cur - maxin : 0;
  size_t show = app->input.len - start;
  if (show > (size_t)maxin)
    show = maxin;
  if (show)
    buf_append_n(&frame, app->input.buf + start, show);
  else if (cols >= 42)
    buf_append(&frame, T_MUTED "Ask a question or describe a change…");
  rule(&frame, rows - 2, pad, cols - 2 * pad + 1);
  at(&frame, rows - 2, pad, T_MINT "╰");
  at(&frame, rows - 1, pad, T_GOLD);
  if (app->generating) {
    char live[80];
    snprintf(live, sizeof live, "◌  Generating · %.1fs elapsed · Esc cancel",
             (now_ms() - app->started_ms) / 1000.0);
    buf_append(&frame, live);
  } else if (app->scroll)
    buf_append(&frame, "History · PgUp/PgDn scroll · Ctrl+E returns to latest");
  else if (app->notice[0])
    buf_append_n(&frame, app->notice, strnlen(app->notice, (size_t)(cols - pad)));
  else {
    buf_append(&frame, T_MUTED "↵ send   " T_MINT "/model" T_MUTED " switch");
    if (cols >= 60)
      buf_append(&frame, "   /files workspace   PgUp history");
  }
  at(&frame, edit, pad + 4 + (int)(cur - start), "\033[?7h\033[?25h");
  size_t off = 0;
  while (off < frame.len) {
    ssize_t n = write(1, frame.data + off, frame.len - off);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      break;
    off += (size_t)n;
  }
  buf_free(&frame);
  buf_free(&all);
}
