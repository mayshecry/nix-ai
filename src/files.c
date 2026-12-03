#include "app.h"
#include <dirent.h>
#include <limits.h>
#include <poll.h>
#include <sys/mman.h>

typedef struct {
  char path[PATH_MAX];
  dev_t dev;
  ino_t ino;
} Root;
typedef struct {
  Root root[2];
  volatile sig_atomic_t index;
} State;
typedef struct {
  char *name;
  mode_t mode;
} Entry;
static State *state;

bool files_init(void) {
  state = mmap(NULL, sizeof *state, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (state == MAP_FAILED)
    return false;
  Root *r = &state->root[0];
  struct stat st;
  if (!getcwd(r->path, sizeof r->path) || stat(".", &st))
    return false;
  r->dev = st.st_dev;
  r->ino = st.st_ino;
  return true;
}

bool files_restore(void) {
  Root *r = &state->root[state->index];
  if (!r->path[0])
    return true;
  int fd = open(r->path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0)
    return false;
  struct stat st;
  bool ok = !fstat(fd, &st) && st.st_dev == r->dev && st.st_ino == r->ino && !fchdir(fd);
  close(fd);
  return ok;
}

static bool choose(int fd) {
  struct stat st;
  if (fstat(fd, &st))
    return false;
  char link[64];
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  int i = 1 - state->index;
  Root *r = &state->root[i];
  ssize_t n = readlink(link, r->path, sizeof r->path - 1);
  if (n < 1 || n == (ssize_t)sizeof r->path - 1)
    return false;
  r->path[n] = 0;
  if (fchdir(fd))
    return false;
  r->dev = st.st_dev;
  r->ino = st.st_ino;
  state->index = i;
  return true;
}

static int input_key(int timeout) {
  struct pollfd p = {.fd = 0, .events = POLLIN};
  unsigned char c;
  int n;
  do {
    n = poll(&p, 1, timeout);
  } while (n < 0 && errno == EINTR);
  return n > 0 && read(0, &c, 1) == 1 ? c : -1;
}

static void literal(const char *s, size_t n, int width) {
  for (size_t i = 0; i < n && width > 0; i++) {
    unsigned char c = s[i];
    if (c >= 32 && c < 127 && c != '\\') {
      putchar(c);
      width--;
    } else {
      if (width < 4)
        break;
      printf("\\x%02X", c);
      width -= 4;
    }
  }
}

static int compare(const void *l, const void *r) {
  const Entry *a = l, *b = r;
  if (S_ISDIR(a->mode) != S_ISDIR(b->mode))
    return S_ISDIR(a->mode) ? -1 : 1;
  return strcmp(a->name, b->name);
}

static void preview(int dir, const char *name, App *app) {
  int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  char data[8192];
  struct stat st;
  ssize_t n =
      (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode)) ? read(fd, data, sizeof data) : -1;
  if (fd >= 0)
    close(fd);
  fputs(T_SURFACE "\033[2J\033[H" T_BADGE " N " T_SURFACE "  Local preview\n\n", stdout);
  if (n < 0)
    puts("Cannot read this file.");
  else {
    size_t pos = 0;
    for (int row = 0; row < app->term.rows - 6 && pos < (size_t)n; row++) {
      size_t start = pos;
      while (pos < (size_t)n && data[pos] != '\n')
        pos++;
      literal(data + start, pos - start, app->term.cols - 2);
      putchar('\n');
      pos++;
    }
  }
  secure_wipe(data, sizeof data);
  fputs(T_MUTED "First screen only · any key returns", stdout);
  fflush(stdout);
  input_key(-1);
}

bool files_open(App *app, const char *arg) {
  while (*arg == ' ')
    arg++;
  int fd = open(*arg ? arg : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  bool picked = false, hidden = false;
  if (fd < 0)
    goto done;
  if (*arg) {
    picked = choose(fd);
    goto done;
  }
  size_t cursor = 0;
  const char *hint = "Enter open/preview · s select folder · . hidden · Esc cancel";
  for (;;) {
    int scan = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = scan < 0 ? NULL : fdopendir(scan);
    if (!d) {
      if (scan >= 0)
        close(scan);
      break;
    }
    Entry *entries = NULL;
    size_t count = 0, cap = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") ||
          (!hidden && e->d_name[0] == '.'))
        continue;
      struct stat st;
      if (fstatat(fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW))
        continue;
      if (count == cap) {
        cap = cap ? cap * 2 : 32;
        entries = xrealloc(entries, cap * sizeof *entries);
      }
      entries[count++] = (Entry){xstrdup(e->d_name), st.st_mode};
    }
    closedir(d);
    if (count)
      qsort(entries, count, sizeof *entries, compare);
    int action = 0;
    do {
      term_size(&app->term);
      int width = app->term.cols;
      size_t rows = app->term.rows > 8 ? (size_t)app->term.rows - 7 : 1;
      if (cursor > count)
        cursor = count;
      size_t first = cursor / rows * rows;
      char id[64], path[PATH_MAX];
      snprintf(id, sizeof id, "/proc/self/fd/%d", fd);
      ssize_t n = readlink(id, path, sizeof path);
      fputs(T_SURFACE "\033[2J\033[H" T_BADGE " N " T_SURFACE "  Workspace browser\n\n" T_MINT
                      "  ",
            stdout);
      if (n > 0)
        literal(path, (size_t)n, width - 3);
      printf("\n" T_MUTED "  %zu entries · local only\n\n", count);
      for (size_t i = first; i <= count && i < first + rows; i++) {
        const char *name = i ? entries[i - 1].name : "..";
        printf("%s %s  ", i == cursor ? T_BADGE : T_SURFACE,
               i == 0 || S_ISDIR(entries[i - 1].mode) ? "DIR "
               : S_ISREG(entries[i - 1].mode)         ? "FILE"
                                                      : "LINK");
        literal(name, strlen(name), width - 8);
        fputs(T_SURFACE "\n", stdout);
      }
      printf("\033[%d;1H" T_MUTED "%.*s", app->term.rows - 1, width - 1, hint);
      fflush(stdout);
      int k = input_key(-1);
      if (k == 27 && input_key(80) == '[') {
        int a = input_key(80);
        k = a == 'A' ? 'k' : a == 'B' ? 'j' : 27;
      }
      if (k == 'k' && cursor)
        cursor--;
      if (k == 'j' && cursor < count)
        cursor++;
      if (k == 's') {
        picked = choose(fd);
        action = 2;
      }
      if (k == 'q' || k == 27 || k < 0 || k == 3 || k == 4)
        action = 2;
      if (k == '.') {
        hidden = !hidden;
        cursor = 0;
        action = 1;
      }
      if (k == '\r' || k == '\n' || k == 127) {
        bool up = !cursor || k == 127;
        if (up || S_ISDIR(entries[cursor - 1].mode)) {
          int next = openat(fd, up ? ".." : entries[cursor - 1].name,
                            O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
          if (next >= 0) {
            close(fd);
            fd = next;
            cursor = 0;
            action = 1;
          }
        } else if (S_ISREG(entries[cursor - 1].mode))
          preview(fd, entries[cursor - 1].name, app);
      }
    } while (!action);
    for (size_t i = 0; i < count; i++)
      free(entries[i].name);
    free(entries);
    if (action == 2)
      break;
  }
done:
  if (fd >= 0)
    close(fd);
  snprintf(app->notice, sizeof app->notice, "%s",
           picked ? "Workspace selected"
           : *arg ? "Cannot select directory"
                  : "Workspace unchanged");
  return picked;
}

const char *workspace_path(void) {
  return state->root[state->index].path;
}
