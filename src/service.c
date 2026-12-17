#include "app.h"

int service_port;

#if !defined(NIX_WINDOWS)
static bool active(bool user) {
  pid_t pid = fork();
  if (pid < 0)
    return false;
  if (!pid) {
    int fd = open("/dev/null", O_RDWR);
    if (fd < 0)
      _exit(1);
    for (int i = 0; i < 3; ++i)
      if (dup2(fd, i) < 0)
        _exit(1);
    if (fd > 2)
      close(fd);
    sigset_t mask;
    sigemptyset(&mask);
    signal(SIGALRM, SIG_DFL);
    sigprocmask(SIG_SETMASK, &mask, NULL);
    alarm(1);
    execlp("systemctl", "systemctl", user ? "--user" : "--system", "--no-pager", "is-active",
           "--quiet", "ollama.service", (char *)NULL);
    _exit(127);
  }
  int status;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      return false;
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

static bool api_ready(int port) {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return false;
  struct timeval tv = {.tv_usec = 400000};
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  struct sockaddr_in addr = {.sin_family = AF_INET,
                             .sin_port = htons(port),
                             .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  const char req[] =
      "GET /api/version HTTP/1.0\r\nHost: localhost\r\nConnection: close\r\n\r\n";
  char response[4096] = {0};
  size_t used = 0;
  bool ok = false;
  if (!connect(fd, (struct sockaddr *)&addr, sizeof addr) &&
      send(fd, req, sizeof req - 1, MSG_NOSIGNAL) == (ssize_t)sizeof req - 1) {
    int64_t deadline = now_ms() + 800;
    while (used < sizeof response - 1 && now_ms() < deadline) {
      ssize_t n = read(fd, response + used, sizeof response - 1 - used);
      if (n <= 0)
        break;
      used += (size_t)n;
      char *body = strstr(response, "\r\n\r\n");
      if (body &&
          (!strncmp(response, "HTTP/1.1 200 ", 13) ||
           !strncmp(response, "HTTP/1.0 200 ", 13)) &&
          strstr(body, "\"version\"")) {
        ok = true;
        break;
      }
    }
  }
  close(fd);
  return ok;
}

bool service_detect(int port) {
  if (port < 1 || port > 65535)
    return false;
#if defined(NIX_WINDOWS)
  if (!api_ready(port))
    return false;
#else
  if ((!active(false) && !active(true)) || !api_ready(port))
    return false;
#endif
  service_port = port;
  return true;
}
