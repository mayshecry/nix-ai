#include "app.h"
#include <locale.h>
#include <sys/mman.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
char *selected_model;
bool no_local;
static volatile sig_atomic_t expired, stopped;
static void supervise(int sig) {
  if (sig == SIGALRM)
    expired = 1;
  else
    stopped = 1;
}
int main(int argc, char **argv) {
  setlocale(LC_CTYPE, "");
  if (argc > 1 && !strcmp(argv[1], "--debug-web")) {
    struct rlimit limit = {0, 0};
    setrlimit(RLIMIT_CORE, &limit);
    return debug_web_cli(argc, argv);
  }
  unsigned seconds = 0;
  bool external = false, force_private = false, cloud = false, webserver = false;
  int port = getenv("OLLAMA_PORT") ? atoi(getenv("OLLAMA_PORT")) : DEFAULT_PORT;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--cloud"))
      cloud = true;
    if (!strcmp(argv[i], "--webserver"))
      webserver = true;
    if (!strcmp(argv[i], "--private-server"))
      force_private = true;
    if (!strcmp(argv[i], "--port") && i + 1 < argc)
      port = atoi(argv[i + 1]);
    if (!strcmp(argv[i], "--cloud") || !strcmp(argv[i], "--external-server"))
      external = true;
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
      print_help(argv[0]);
      return 0;
    }
    if (!strcmp(argv[i], "--wipe") && i + 1 < argc) {
      int n = atoi(argv[++i]);
      if (n > 0)
        seconds = (unsigned)n;
    }
  }
  struct termios saved;
  if (!webserver && (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) ||
                     tcgetattr(STDIN_FILENO, &saved))) {
    if (getenv("SSH_TTY") || getenv("SSH_CONNECTION"))
      fputs("Nix-AI needs an interactive SSH terminal. Reconnect with `ssh -t` "
            "(or `ssh -tt` if your client still does not allocate a PTY).\n",
            stderr);
    else
      fputs("An interactive terminal is required; run from a terminal, not a pipe.\n", stderr);
    return 1;
  }
  struct rlimit limit = {0, 0};
  setrlimit(RLIMIT_CORE, &limit);
  struct sigaction sa = {0};
  sa.sa_handler = supervise;
  sigaction(SIGALRM, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGHUP, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sigset_t mask, old;
  sigemptyset(&mask);
  int signals[] = {SIGALRM, SIGTERM, SIGHUP, SIGINT, SIGCHLD};
  for (size_t i = 0; i < 5; i++)
    sigaddset(&mask, signals[i]);
  sigprocmask(SIG_BLOCK, &mask, &old);
  if (external && force_private) {
    fputs("Choose only one server mode.\n", stderr);
    return 2;
  }
  selected_model = mmap(NULL, 128, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (!files_init() || selected_model == MAP_FAILED)
    return 1;
  if (!cloud) {
    fputs(webserver ? "Nix-AI · Starting browser server…\n"
                    : "Nix-AI · Getting Ollama ready — checking the local server…",
          stdout);
    fflush(stdout);
  }
  bool reuse = !external && !force_private && service_detect(port);
  pid_t server = external || reuse ? 0 : private_start();
  if (!cloud && !webserver) {
    fputs("\r\033[2K", stdout);
    fflush(stdout);
  }
  if (server < 0) {
    fputs("Private Ollama failed to start. Check that ollama is on PATH and its loopback "
          "API can be verified. No external fallback.\n",
          stderr);
    if (force_private)
      return 1;
    server = 0;
    private_port = 0;
    no_local = true;
  }
  for (;;) {
    pid_t child = fork();
    if (child < 0) {
      private_stop(server);
      return 1;
    }
    if (!child) {
#if defined(__linux__)
      prctl(PR_SET_DUMPABLE, 0);
      (void)mlockall(MCL_CURRENT | MCL_ONFAULT);
#endif
      umask(077);
      sigprocmask(SIG_SETMASK, &old, NULL);
      signal(SIGPIPE, SIG_IGN);
      if (!files_restore()) {
        fputs("Selected workspace moved or unavailable; restart to choose another.\n", stderr);
        return 1;
      }
      return webserver ? web_session(argc, argv) : session(argc, argv);
    }
    alarm(seconds);
    int status = 0;
    while (!expired && !stopped && waitpid(child, &status, WNOHANG) == 0) {
      if (server) {
        siginfo_t info = {0};
        if (waitid(P_PID, server, &info, WEXITED | WNOHANG | WNOWAIT) || info.si_pid) {
          stopped = 1;
          break;
        }
      }
      int sig = sigwaitinfo(&mask, NULL);
      if (sig > 0 && sig != SIGCHLD)
        supervise(sig);
    }
    alarm(0);
    if (expired || stopped) {
      kill(child, SIGKILL);
      waitpid(child, &status, 0);
    }
    if (!webserver)
      tcsetattr(0, TCSAFLUSH, &saved);
    if (!webserver && (expired || stopped || WIFSIGNALED(status))) {
      const char reset[] =
          "\033[?7h\033[?25h\033[?1000l\033[?1006l\x1b[0m\x1b[2J\x1b[H\x1b[?1049l";
      (void)write(1, reset, sizeof reset - 1);
    }
    if (!expired || stopped) {
      private_stop(server);
      return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    expired = 0;
  }
}
