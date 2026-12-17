#include "app.h"
#include <poll.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

static const char *workspace_target(char *path, bool directory) {
  char *src = path, *dst = path;
  size_t n = strlen(src);
  if (n >= 2 && (src[0] == '"' || src[0] == 39 || src[0] == '`') && src[n - 1] == src[0]) {
    src[n - 1] = 0;
    src++;
  }
  if (*src == '/') {
    char *root = getcwd(NULL, 0);
    if (!root)
      return "Rejected: workspace location is unavailable";
    n = strlen(root);
    bool inside = !strncmp(src, root, n) && (n == 1 || src[n] == '/' || !src[n]);
    free(root);
    if (!inside)
      return "Rejected: destination is outside the selected workspace";
    src += n;
  }
  n = strlen(src);
  if (!directory && n && src[n - 1] == '/')
    return "Rejected: file path ends with a slash";
  while (*src) {
    while (*src == '/')
      src++;
    char *part = src;
    while (*src && *src != '/')
      src++;
    size_t size = (size_t)(src - part);
    if (!size || (size == 1 && *part == '.'))
      continue;
    if (size == 2 && !memcmp(part, "..", 2))
      return "Rejected: parent traversal (..) is not allowed";
    if (*part == '.')
      return "Rejected: hidden names are not enabled";
    if (size > 255)
      return "Rejected: a path component exceeds 255 bytes";
    for (size_t i = 0; i < size; i++) {
      unsigned char c = part[i];
      if (!(isalnum(c) || strchr(" -_.()", c)))
        return "Rejected: unsupported path character; use letters, digits, spaces, -_.()";
    }
    if (dst != path)
      *dst++ = '/';
    memmove(dst, part, size);
    dst += size;
  }
  *dst = 0;
  return dst == path ? "Rejected: specify a name inside the workspace" : NULL;
}

static int parent_dir(char *path, char **leaf) {
  int fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  for (;;) {
    char *slash = strchr(path, '/');
    if (slash)
      *slash = 0;
    if (fd < 0)
      return -1;
    if (!slash) {
      *leaf = path;
      return fd;
    }
    int next = openat(fd, path, O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC);
    close(fd);
    fd = next;
    path = slash + 1;
  }
}

static int key(void) {
  unsigned char c;
  for (;;) {
    fd_set f;
    FD_ZERO(&f);
    FD_SET(0, &f);
    int rc = select(1, &f, NULL, NULL, NULL);
    if (rc < 0 && errno == EINTR)
      continue;
    if (rc <= 0 || read(0, &c, 1) != 1)
      return -1;
    return c;
  }
}

static int event_byte(void) {
  struct pollfd fd = {.fd = 0, .events = POLLIN};
  return poll(&fd, 1, 120) > 0 ? key() : -1;
}

static int review_button(int row, bool last, int width, int height) {
  const char *primary = last ? "[ Accept once ]" : "[ Next page ]";
  int len = (int)strlen(primary);
  for (;;) {
    printf("\033[%d;1H\033[2K" T_BADGE "%s" T_SURFACE "  " T_GOLD "[ Deny ]" T_SURFACE, row,
           primary);
    fflush(stdout);
    int c = key();
    if (c != 27)
      return c;
    if (event_byte() != '[' || event_byte() != '<')
      return -1;
    char buf[32];
    size_t n = 0;
    while (n < sizeof buf - 1) {
      c = event_byte();
      if (c == 'M' || c == 'm')
        break;
      if (c < 0 || (!isdigit((unsigned char)c) && c != ';'))
        return -1;
      if (n >= 20)
        return -1;
      buf[n++] = (char)c;
    }
    buf[n] = 0;
    unsigned b, x, y;
    int end = 0;
    if (sscanf(buf, "%3u;%5u;%5u%n", &b, &x, &y, &end) != 3 || end != (int)n)
      return -1;
    if (c != 'M' || b != 0 || y != (unsigned)row)
      continue;
    struct winsize ws;
    if (!ioctl(1, TIOCGWINSZ, &ws) && ws.ws_col && ws.ws_row &&
        (ws.ws_col != width || ws.ws_row != height))
      return -1;
    if (x >= 1 && x <= (unsigned)len)
      return last ? 256 : ' ';
    if (x >= (unsigned)len + 3 && x <= (unsigned)len + 10)
      return -1;
  }
}

bool approve(App *app, const char *proposal) {
  if (web_mode)
    return web_approve(proposal);
  if (app->debug_web) {
    for (const unsigned char *p = (const unsigned char *)proposal; *p; p++) {
      if (*p == '\n' || (*p >= 32 && *p < 127))
        fputc(*p, stderr);
      else
        fprintf(stderr, "\\x%02x", *p);
    }
    fputs("\nType ALLOW to search: ", stderr);
    fflush(stderr);
    char line[16];
    if (!fgets(line, sizeof line, stdin) || strcmp(line, "ALLOW\n"))
      return false;
    fputs("Searching the web...\n", stderr);
    return true;
  }
  tcflush(0, TCIFLUSH);
  size_t n = strlen(proposal), pos = 0;
  bool accepted = false;
  fputs("\033[?1000h\033[?1006h", stdout);
  do {
    term_size(&app->term);
    if (app->term.rows < 8 || app->term.cols < 28)
      break;
    int rows = app->term.rows - 6, width = app->term.cols - 2;
    fputs(T_SURFACE "\033[2J\033[H" T_BADGE " N " T_SURFACE T_GOLD "  Permission review" T_MUTED
                    "   /   Local action\nExact proposal · "
                    "escaped bytes · nothing executed yet\n\n" T_TEXT,
          stdout);
    for (int row = 0; row < rows && pos < n; row++) {
      int used = 0;
      while (pos < n) {
        unsigned char c = proposal[pos];
        int cost = c == '\\' ? 2 : c >= 32 && c < 127 ? 1 : 4;
        if (used + cost > width)
          break;
        pos++;
        if (c == '\n')
          break;
        if (cost == 1)
          putchar(c);
        else if (cost == 2)
          fputs("\\\\", stdout);
        else
          printf("\\x%02X", c);
        used += cost;
      }
      putchar('\n');
    }
    bool last = pos == n;
    printf("\033[%d;1H%s", app->term.rows - 2,
           last ? "Type ALLOW + Enter or click" : "Space or click to continue");
    int c = review_button(app->term.rows - 1, last, app->term.cols, app->term.rows);
    if (!last) {
      if (c == ' ')
        continue;
      break;
    }
    if (c == 256)
      accepted = true;
    else if (c == 'A') {
      const char *rest = "LLOW";
      while (*rest && key() == *rest)
        rest++;
      if (!*rest) {
        c = key();
        accepted = c == '\r' || c == '\n';
      }
    }
    break;
  } while (pos < n);
  fputs("\033[?1000l\033[?1006l", stdout);
  fflush(stdout);
  tcflush(0, TCIFLUSH);
  return accepted;
}

#define MAX_ARGS 128

typedef struct {
  char *argv[MAX_ARGS + 1];
  char executable[4096];
  unsigned argc;
} Command;

static const char *parse_command(char *line, Command *cmd) {
  char *r = line, *w = line;
  while (*r) {
    while (*r == ' ' || *r == '\t')
      r++;
    if (!*r)
      break;
    if (cmd->argc == MAX_ARGS)
      return "Too many arguments";
    cmd->argv[cmd->argc++] = w;
    char quote = 0;
    while (*r && (quote || (*r != ' ' && *r != '\t'))) {
      char c = *r++;
      if (!quote && (c == '\'' || c == '\"')) {
        quote = c;
        continue;
      }
      if (quote && c == quote) {
        quote = 0;
        continue;
      }
      if (c == '\\' && quote != '\'') {
        if (!*r)
          return "Trailing escape in command";
        c = *r++;
      } else if (!quote && strchr("|&;<>`$()", c))
        return "Use one executable per request; quote literal shell punctuation";
      if ((unsigned char)c < 32 || c == 127)
        return "Control bytes are not allowed in commands";
      *w++ = c;
    }
    if (quote)
      return "Unclosed quote in command";
    while (*r == ' ' || *r == '\t')
      r++;
    *w++ = 0;
  }
  if (!cmd->argc || !cmd->argv[0][0])
    return "Missing executable";
  const char *name = cmd->argv[0], *paths = getenv("PATH");
  if (!paths)
    paths = "/usr/local/bin:/usr/bin:/bin";
  for (;;) {
    const char *end = strchr(paths, ':');
    size_t len = end ? (size_t)(end - paths) : strlen(paths);
    bool explicit_path = strchr(name, '/') != NULL;
    int n = explicit_path ? snprintf(cmd->executable, sizeof cmd->executable, "%s", name)
            : len && len < sizeof cmd->executable && paths[0] == '/'
                ? snprintf(cmd->executable, sizeof cmd->executable, "%.*s/%s", (int)len, paths,
                           name)
                : -1;
    struct stat st;
    if (n > 0 && n < (int)sizeof cmd->executable && !stat(cmd->executable, &st) &&
        S_ISREG(st.st_mode) && !access(cmd->executable, X_OK))
      return NULL;
    if (explicit_path || !end)
      break;
    paths = end + 1;
  }
  return "Executable not found or not executable (use ./name for workspace programs)";
}

static int run_command(Command *cmd, char *message, size_t size) {
  int p[2];
  if (cloexec_pipe(p))
    return -1;
  pid_t owner = getpid(), pid = fork();
  if (!pid) {
#if defined(__linux__)
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != owner || setsid() < 0 ||
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
      _exit(126);
#else
    if (getppid() != owner || setsid() < 0)
      _exit(126);
#endif
    int null = open("/dev/null", O_RDONLY);
    if (null < 0 || dup2(null, 0) < 0 || dup2(p[1], 1) < 0 || dup2(p[1], 2) < 0)
      _exit(126);
#if defined(__linux__)
    if (close_range(3, ~0U, 0))
      _exit(126);
#else
    long maxfd = sysconf(_SC_OPEN_MAX);
    if (maxfd < 0 || maxfd > 65536)
      maxfd = 65536;
    for (int fd = 3; fd < maxfd; fd++)
      close(fd);
#endif
    const char *path = getenv("PATH");
    char *path_env = NULL;
    if (asprintf(&path_env, "PATH=%s", path ? path : "/usr/local/bin:/usr/bin:/bin") < 0)
      _exit(126);
    char *const env[] = {path_env, "LC_ALL=C", NULL};
    execve(cmd->executable, cmd->argv, env);
    _exit(errno == ENOENT ? 127 : 126);
  }
  close(p[1]);
  if (pid < 0) {
    close(p[0]);
    return -1;
  }
  Buffer captured;
  buf_init(&captured);
  if (web_mode) {
    web_command_log("", 0, false);
  } else {
    fputs("\033[2J\033[HLOCAL COMMAND OUTPUT · Esc cancels · not sent to model\n", stdout);
    fflush(stdout);
  }
  int status = 0;
  size_t seen = 0;
  bool cancelled = false, timed = false, eof = false;
  int64_t until = now_ms() + 120000;
  for (;;) {
    if (now_ms() >= until) {
      timed = true;
      break;
    }
    if (web_mode && web_cancel) {
      cancelled = true;
      break;
    }
    struct pollfd events[] = {{.fd = eof ? -1 : p[0], .events = POLLIN},
                              {.fd = web_mode ? -1 : 0, .events = POLLIN}};
    int ready = poll(events, 2, 60);
    if (ready < 0) {
      if (errno == EINTR)
        continue;
      cancelled = true;
      break;
    }
    if (events[1].revents & POLLIN) {
      unsigned char c;
      if (read(0, &c, 1) == 1 && (c == 27 || c == 3)) {
        cancelled = true;
        break;
      }
    }
    if (events[0].revents) {
      unsigned char bytes[4096];
      ssize_t n = read(p[0], bytes, sizeof bytes);
      if (n <= 0)
        eof = true;
      for (ssize_t i = 0; i < n && seen < 4096; i++, seen++) {
        int c = bytes[i];
        if (web_mode) {
          if (c == '\n' || (c >= 32 && c < 127))
            buf_append_c(&captured, (char)c);
          else {
            char escaped[8];
            snprintf(escaped, sizeof escaped, "\\x%02X", c);
            buf_append(&captured, escaped);
          }
        } else if (c == '\n' || (c >= 32 && c < 127))
          putchar(c);
        else
          printf("\\x%02X", c);
      }
      if (web_mode)
        web_command_log(captured.data ? captured.data : "", captured.len, false);
      else
        fflush(stdout);
    }
    siginfo_t info = {0};
    if (waitid(P_PID, pid, &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid &&
        (eof || !events[0].revents))
      break;
  }
  kill(-pid, SIGKILL);
  kill(pid, SIGKILL);
  close(p[0]);
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      return -1;
  if (cancelled || timed)
    snprintf(message, size, "Command %s", timed ? "timed out" : "cancelled");
  else if (WIFEXITED(status) && WEXITSTATUS(status))
    snprintf(message, size, "Command exited with status %d", WEXITSTATUS(status));
  else if (WIFSIGNALED(status))
    snprintf(message, size, "Command stopped by signal %d", WTERMSIG(status));
  if (web_mode) {
    web_command_log(captured.data ? captured.data : "", captured.len, true);
    buf_free(&captured);
  } else {
    fputs("\nEnd of preview (max 4096 bytes). Press any key.", stdout);
    fflush(stdout);
    key();
  }
  return *message ? -1 : 0;
}

static bool safe_text(const unsigned char *s, size_t n) {
  for (size_t i = 0; i < n;) {
    unsigned c = s[i++];
    if (c < 128) {
      if ((c < 32 && c != 9 && c != 10 && c != 13) || c == 127)
        return false;
      continue;
    }
    unsigned k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    if (c < 0xc2 || c > 0xf4 || k > n - i)
      return false;
    unsigned value = c & (0x7f >> (k + 1));
    for (unsigned j = 0; j < k; j++) {
      unsigned b = s[i++];
      if ((b & 0xc0) != 0x80)
        return false;
      value = (value << 6) | (b & 63);
    }
    if (value < 160 || (k == 2 && value < 0x800) || (k == 3 && value < 0x10000) ||
        value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
      return false;
  }
  return true;
}

static const char *snapshot(int parent, const char *leaf, Buffer *out, unsigned first,
                            unsigned last) {
  int fd = openat(parent, leaf, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  if (fd < 0)
    return errno == ENOENT
               ? "File not found in selected workspace; use /files to check its name"
               : strerror(errno);
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 ||
      (!first && st.st_size > 32768)) {
    close(fd);
    fd = -1;
  }
  if (fd < 0)
    return "Read requires a readable regular file, no links; for large files use path#L1-L80";
  unsigned lineno = 1;
  size_t scanned = 0;
  bool hit = false;
  char bytes[4096];
  const char *err = NULL;
  for (;;) {
    ssize_t n = read(fd, bytes, sizeof bytes);
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0)
      err = "File read failed";
    if (n <= 0)
      break;
    if (first) {
      scanned += (size_t)n;
      if (scanned > 8 * 1024 * 1024) {
        err = "Range scan exceeds 8 MiB";
        break;
      }
      for (ssize_t i = 0; i < n && lineno <= last; i++) {
        if (lineno >= first) {
          hit = true;
          if (out->len == 32768) {
            err = "Selected lines exceed 32 KiB";
            break;
          }
          buf_append_c(out, bytes[i]);
        }
        if (bytes[i] == '\n')
          lineno++;
      }
      if (err || lineno > last)
        break;
      continue;
    }
    if (out->len + (size_t)n > 32768) {
      err = "File exceeds 32 KiB";
      break;
    }
    buf_append_n(out, bytes, (size_t)n);
  }
  close(fd);
  secure_wipe(bytes, sizeof bytes);
  if (first && !err && !hit)
    err = "Requested lines start beyond end of file";
  if (!err && !safe_text((unsigned char *)out->data, out->len))
    err = "Binary, control or invalid UTF-8 data refused";
  return err;
}

static const char *open_folder(char *path, int *fd) {
  if (!strcmp(path, ".") || !strcmp(path, "./"))
    *fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  else {
    const char *err = workspace_target(path, true);
    if (err)
      return err;
    char *leaf = NULL;
    int parent = parent_dir(path, &leaf);
    if (parent < 0)
      return "Folder not accessible in selected workspace";
    *fd = openat(parent, leaf, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(parent);
  }
  return *fd < 0 ? "Folder not accessible in selected workspace" : NULL;
}
bool agent_review(App *app) {
  char *p = app->response.data;
  if (!p)
    return false;
  size_t original = strlen(p);
  if (original != app->response.len)
    return false;
  while (*p == ' ' || *p == '\t' || *p == '\n')
    p++;
  if (!strncmp(p, "```\n", 4) || !strncmp(p, "```text\n", 8)) {
    char *start = strchr(p, '\n') + 1, *end = p + strlen(p);
    while (end > start && end[-1] == '\n')
      end--;
    if (end - start < 4 || memcmp(end - 4, "\n```", 4))
      return false;
    end[-4] = 0;
    p = start;
  }
  if (!strncasecmp(p, "BROWSE ", 7))
    return browse_web(app, p + 7);
  if (!strncasecmp(p, "SEARCH ", 7)) {
    if (app->hist.len && !strcmp(app->hist.v[app->hist.len - 1].role, "assistant"))
      app->hist.v[app->hist.len - 1].hidden = true;
    return search_web(app, p + 7);
  }
  bool mapping = !strncasecmp(p, "MAP ", 4) || !strcasecmp(p, "MAP");
  Command command = {0};
  char cmd_message[96] = {0};
  bool file = !strncasecmp(p, "CREATE ", 7), dir = !strncasecmp(p, "MKDIR ", 6),
       cmd = !strncasecmp(p, "RUN ", 4), reading = !strncasecmp(p, "READ ", 5);
  if (!file && !dir && !cmd && !reading && !mapping)
    return false;
  const char *arg = mapping && strlen(p) == 3 ? "."
                                              : p + (file      ? 7
                                                     : dir     ? 6
                                                     : reading ? 5
                                                               : 4),
             *nl = strchr(arg, '\n');
  size_t len = nl ? (size_t)(nl - arg) : strlen(arg);
  unsigned first = 0, last = 0;
  char range[48] = {0};
  char path[4096], *leaf = NULL;
  Buffer payload;
  buf_init(&payload);
  Buffer review;
  buf_init(&review);
  int fd = -1, rc = -1;
  const char *result = NULL;
  while (len && (*arg == ' ' || *arg == '\t')) {
    arg++;
    len--;
  }
  while (len && (arg[len - 1] == ' ' || arg[len - 1] == '\t'))
    len--;
  if (!len || len >= sizeof path)
    result = "Rejected: expected a name of 1 to 4095 bytes";
  else if (file && !nl)
    result = "Rejected: put file contents on the line after CREATE name";
  else if (!file && nl && nl[1 + strspn(nl + 1, " \t\n")])
    result = "Rejected: send only one action without explanations";
  if (result)
    goto finish;
  memcpy(path, arg, len);
  path[len] = 0;
  if (mapping) {
    buf_append(&review, "MAP ");
    buf_append(&review, path);
    buf_append(&review, " (relative names only)\nShare with: ");
    buf_append(&review, provider_name(app->provider));
    buf_append(&review, " / ");
    buf_append(&review, app->ollama.model);
    buf_append(&review, "\n\n");
    result = open_folder(path, &fd);
    if (result)
      goto finish;
    project_map(fd, &review);
    fd = -1;
  } else if (cmd) {
    result = parse_command(path, &command);
    if (result) {
      if (command.argc && !strncmp(result, "Executable not found", 20)) {
        snprintf(cmd_message, sizeof cmd_message,
                 "Not found or not executable: %.45s · nothing ran", command.argv[0]);
        result = cmd_message;
      }
      goto finish;
    }
    buf_append(&review, "RUN ONCE · runs as your user, not sandboxed\nWorkspace: ");
    buf_append(&review, workspace_path());
    buf_append(&review, "\nExecutable: ");
    buf_append(&review, command.executable);
    for (unsigned i = 1; i < command.argc; i++) {
      char index[32];
      snprintf(index, sizeof index, "\nArgument %u: ", i);
      buf_append(&review, index);
      buf_append(&review, command.argv[i]);
    }
    buf_append(
        &review,
        "\nMay access files outside this folder, use the network, or launch other programs.");
  } else {
    char *suffix = reading ? strrchr(path, '#') : NULL;
    if (suffix) {
      int taken = 0;
      if (sscanf(suffix, "#L%7u-L%7u%n", &first, &last, &taken) != 2 || suffix[taken] ||
          !first || last < first || last - first >= 500) {
        result = "Use #L1-L80 (up to 500 lines)";
        goto finish;
      }
      snprintf(range, sizeof range, "#L%u-L%u", first, last);
      *suffix = 0;
    }
    result = workspace_target(path, dir);
    if (result)
      goto finish;
    buf_append(&review, dir ? "MKDIR ./" : reading ? "READ ./" : "CREATE ./");
    buf_append(&review, path);
    buf_append(&review, range);
    if (file)
      buf_append(&review, nl);
    fd = parent_dir(path, &leaf);
  }
  if (!cmd && !mapping && fd < 0) {
    result = errno == ENOENT
                 ? (reading ? "Folder not found in selected workspace; use /files to choose "
                              "the project root"
                            : "Rejected: parent missing; request MKDIR for the parent first")
             : errno == ENOTDIR || errno == ELOOP
                 ? "Rejected: parent must be a real directory, not a file or symlink"
             : errno == EACCES ? "Rejected: no permission to open the parent directory"
                               : "Rejected: could not open the parent directory";
    goto finish;
  }
  if (reading) {
    result = snapshot(fd, leaf, &payload, first, last);
    if (result)
      goto finish;
    buf_append(&review, "\nShare with: ");
    buf_append(&review, provider_name(app->provider));
    buf_append(&review, " / ");
    buf_append(&review, app->ollama.model);
    buf_append(&review, "\nApproved text stays in this chat and is sent to that backend.\n\n");
    if (payload.len)
      buf_append_n(&review, payload.data, payload.len);
  }
  if (!(web_mode ? web_approve(review.data) : approve(app, review.data))) {
    result = "Denied: no action taken";
    goto finish;
  }
  if (reading || mapping) {
    hist_add(&app->hist, "user", review.data);
    result = mapping ? "Approved map attached to chat" : "Approved file attached to chat";
    rc = 0;
    goto finish;
  }
  if (cmd)
    rc = run_command(&command, cmd_message, sizeof cmd_message);
  else if (dir)
    rc = mkdirat(fd, leaf, 0700);
  else {
    char temporary[64];
    snprintf(temporary, sizeof temporary, ".nix-ai-%ld-%lld", (long)getpid(),
             (long long)now_ms());
    int out = openat(fd, temporary,
                     O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (out >= 0) {
      size_t left = strlen(++nl);
      const char *data = nl;
      while (left) {
        ssize_t w = write(out, data, left);
        if (w < 0 && errno == EINTR)
          continue;
        if (w <= 0)
          break;
        left -= (size_t)w;
        data += w;
      }
      bool complete = !left && !fsync(out);
      int saved_errno = errno;
      if (close(out))
        complete = false;
      errno = saved_errno;
      if (complete)
        rc = linkat(fd, temporary, fd, leaf, 0);
      saved_errno = errno;
      unlinkat(fd, temporary, 0);
      errno = saved_errno;
    }
  }
  result = rc < 0 ? (cmd_message[0] ? cmd_message : strerror(errno))
           : cmd  ? "Command exited successfully"
           : dir  ? "Directory created"
                  : "File created";
finish:
  buf_free(&payload);
  buf_free(&review);
  snprintf(app->notice, sizeof app->notice, "Local receipt: %s", result);
  hist_add(&app->hist, "user", app->notice);
  if (fd >= 0)
    close(fd);
  tcflush(0, TCIFLUSH);
  return rc == 0;
}
