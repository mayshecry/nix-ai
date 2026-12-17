#include "app.h"
#include <dirent.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

int private_port;

static int unused_port(void) {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t len = sizeof addr;
  int port = 0;
  if (fd >= 0) {
    if (!bind(fd, (struct sockaddr *)&addr, len) &&
        !getsockname(fd, (struct sockaddr *)&addr, &len))
      port = ntohs(addr.sin_port);
    close(fd);
  }
  return port;
}

static bool owns_listener(pid_t pid, int port) {
#if defined(NIX_WINDOWS)
  int status = 0;
  if (waitpid(pid, &status, WNOHANG) != 0)
    return false;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return false;
  struct timeval timeout = {.tv_usec = 300000};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
  struct sockaddr_in addr = {.sin_family = AF_INET,
                             .sin_port = htons((uint16_t)port),
                             .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  bool ok = false;
  if (!connect(fd, (struct sockaddr *)&addr, sizeof addr)) {
    const char req[] = "GET /api/version HTTP/1.0\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    if (send(fd, req, sizeof req - 1, 0) > 0) {
      char response[1024] = {0};
      ssize_t n = recv(fd, response, sizeof response - 1, 0);
      ok = n > 0 && strstr(response, "HTTP/1.") && strstr(response, "\"version\"");
    }
  }
  close(fd);
  return ok;
#else
  FILE *table = fopen("/proc/net/tcp", "re");
  if (!table)
    return false;
  char line[512], expected[64], path[128];
  unsigned long inode = 0;
  while (fgets(line, sizeof line, table)) {
    unsigned ip, local, state;
    unsigned long candidate;
    if (sscanf(line, " %*u: %x:%x %*s %x %*s %*s %*s %*u %*u %lu", &ip, &local, &state,
               &candidate) == 4 &&
        state == 10 && ip == htonl(INADDR_LOOPBACK) && local == (unsigned)port) {
      inode = candidate;
      break;
    }
  }
  fclose(table);
  if (!inode)
    return false;
  snprintf(expected, sizeof expected, "socket:[%lu]", inode);
  snprintf(path, sizeof path, "/proc/%ld/fd", (long)pid);
  DIR *dir = opendir(path);
  if (!dir)
    return false;
  bool found = false;
  struct dirent *entry;
  while ((entry = readdir(dir))) {
    char target[80];
    ssize_t n = readlinkat(dirfd(dir), entry->d_name, target, sizeof target - 1);
    if (n < 0)
      continue;
    target[n] = 0;
    if (!strcmp(target, expected)) {
      found = true;
      break;
    }
  }
  closedir(dir);
  return found;
#endif
}

void private_stop(pid_t pid) {
  if (pid <= 0)
    return;
  kill(-pid, SIGKILL);
  kill(pid, SIGKILL);
  while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
  }
}

pid_t private_start(void) {
  private_port = unused_port();
  if (!private_port)
    return -1;
  pid_t owner = getpid(), pid = fork();
  if (!pid) {
#if defined(__linux__)
    if (setpgid(0, 0) || prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != owner)
      _exit(126);
#else
    if (setpgid(0, 0) || getppid() != owner)
      _exit(126);
#endif
    int fd = open("/dev/null", O_RDWR);
    for (int i = 0; i < 3; i++)
      if (fd < 0 || dup2(fd, i) < 0)
        _exit(126);
    if (fd > 2)
      close(fd);
    char endpoint[64];
    snprintf(endpoint, sizeof endpoint, "127.0.0.1:%d", private_port);
    if (setenv("OLLAMA_HOST", endpoint, 1) || setenv("OLLAMA_NO_CLOUD", "1", 1) ||
        setenv("OLLAMA_DEBUG", "0", 1))
      _exit(126);
    umask(077);
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK, &empty, NULL);
    unsetenv("ONEPROVIDER_API_KEY");
    unsetenv("BRAVE_SEARCH_API_KEY");
    unsetenv("OPENAI_API_KEY");
    unsetenv("ANTHROPIC_API_KEY");
    unsetenv("DEEPSEEK_API_KEY");
    execlp("ollama", "ollama", "serve", (char *)NULL);
    _exit(127);
  }
  if (pid < 0)
    return -1;
  setpgid(pid, pid);
  sigset_t interruptions;
  sigemptyset(&interruptions);
  sigaddset(&interruptions, SIGTERM);
  sigaddset(&interruptions, SIGINT);
  sigaddset(&interruptions, SIGHUP);
  int64_t started = now_ms();
  for (int i = 0; i < 150; i++) {
    if (i % 5 == 0) {
      printf("\r\033[2KNix-AI · Starting Ollama… %.1fs", (now_ms() - started) / 1000.0);
      fflush(stdout);
    }
    siginfo_t info = {0};
    if (waitid(P_PID, pid, &info, WEXITED | WNOHANG | WNOWAIT) || info.si_pid)
      break;
    if (owns_listener(pid, private_port))
      return pid;
    struct timespec delay = {0, 100000000};
    if (sigtimedwait(&interruptions, NULL, &delay) > 0)
      break;
  }
  private_stop(pid);
  return -1;
}
