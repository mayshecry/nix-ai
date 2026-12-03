#include "app.h"
#include <dirent.h>

typedef struct {
  unsigned entries, scanned;
  bool limited, skipped;
} Budget;
static int by_name(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}
static void walk(int fd, const char *prefix, unsigned depth, Buffer *out, Budget *b) {
  DIR *d = fdopendir(fd);
  if (!d) {
    close(fd);
    b->skipped = true;
    return;
  }
  char *names[512];
  size_t count = 0;
  while (count < 512 && b->scanned < 4096) {
    errno = 0;
    struct dirent *e = readdir(d);
    if (!e) {
      if (errno)
        b->skipped = true;
      break;
    }
    b->scanned++;
    const char *s = e->d_name;
    if (s[0] == '.' || !strcmp(s, "node_modules") || !strcmp(s, "build") ||
        !strcmp(s, "target") || !strcmp(s, "__pycache__"))
      continue;
    if (strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._- ()") !=
        strlen(s)) {
      b->skipped = true;
      continue;
    }
    names[count++] = xstrdup(s);
  }
  if (count == 512 || b->scanned >= 4096)
    b->limited = true;
  qsort(names, count, sizeof *names, by_name);
  for (size_t i = 0; i < count; i++) {
    char path[4096];
    struct stat st;
    if (b->entries >= 128 || out->len >= 8192) {
      b->limited = true;
      break;
    }
    if (snprintf(path, sizeof path, "%s%s", prefix, names[i]) >= (int)sizeof path ||
        fstatat(fd, names[i], &st, AT_SYMLINK_NOFOLLOW)) {
      b->skipped = true;
      continue;
    }
    if (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))
      continue;
    if (S_ISREG(st.st_mode) && st.st_nlink != 1)
      continue;
    b->entries++;
    buf_append(out, path);
    if (S_ISDIR(st.st_mode))
      buf_append(out, "/");
    buf_append_c(out, '\n');
    if (S_ISDIR(st.st_mode)) {
      if (depth >= 4 || strlen(path) + 2 > sizeof path) {
        b->limited = true;
        continue;
      }
      int sub = openat(fd, names[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
      if (sub < 0) {
        b->skipped = true;
        continue;
      }
      strcat(path, "/");
      walk(sub, path, depth + 1, out, b);
    }
  }
  for (size_t i = 0; i < count; i++)
    free(names[i]);
  closedir(d);
}
void project_map(int fd, Buffer *out) {
  Budget b = {0};
  walk(fd, "", 1, out, &b);
  if (!b.entries)
    buf_append(out, "(no visible entries)\n");
  if (b.limited)
    buf_append(out, "(partial map: scope limit reached)\n");
  if (b.skipped)
    buf_append(out, "(some entries could not be included)\n");
}
