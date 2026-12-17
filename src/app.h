#pragma once
#if defined(__MSYS__) && !defined(NIX_WINDOWS)
#define NIX_WINDOWS 1
#endif
#define _GNU_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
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
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#define DEFAULT_MODEL "llama2-uncensored:7b"
#define DEFAULT_HOST "localhost"
#define DEFAULT_PORT 11434
#define WIPE_MS 60000
#define READER_BUF 16384
#define T_SURFACE "\033[0;48;2;15;23;27;38;2;224;234;229m"
#define T_BAR "\033[0;48;2;31;48;48;38;2;201;220;210m"
#define T_BADGE "\033[1;48;2;140;237;185;38;2;16;36;31m"
#define T_MINT "\033[38;2;142;240;186m"
#define T_TEAL "\033[38;2;72;165;147m"
#define T_GOLD "\033[38;2;244;194;116m"
#define T_MUTED "\033[22;38;2;150;176;169m"
#define T_LINE "\033[22;38;2;63;91;88m"
#define T_TEXT "\033[22;38;2;229;237;229m"
#define C_RESET "\x1b[0m"
#define C_BOLD "\x1b[1m"
#define C_DIM "\x1b[2m"
#define C_CYAN "\x1b[36m"
#define C_GREEN "\x1b[32m"
#define C_YELLOW "\x1b[33m"
#define C_MAGENTA "\x1b[35m"
#define C_RED "\x1b[31m"
#define C_WHITE "\x1b[97m"
typedef struct {
  char *data;
  size_t len;
  size_t cap;
} Buffer;
typedef struct {
  bool hidden;
  char stats[192];
  char *role;
  char *content;
} Message;
typedef struct {
  Message *v;
  size_t len;
  size_t cap;
} History;
typedef struct {
  char *buf;
  size_t len;
  size_t cap;
  size_t cur;
} Input;
typedef struct {
  int rows;
  int cols;
  struct termios orig;
  bool active;
} Term;
typedef struct {
  char host[256];
  int port;
  char model[128];
} Ollama;
typedef struct App App;
struct App {
  Term term;
  History hist;
  Input input;
  Ollama ollama;
  Buffer response;
  Buffer frame;
  int provider;
  int64_t started_ms, first_text_ms, tokens, eval_ns, last_refresh;
  size_t scroll;
  const char *lookup_request, *evidence_request;
  bool debug_web;
  bool search_answer;
  bool generating;
  bool thinking;
  bool quit;
  bool cancel;
  int64_t wipe_deadline;
  char notice[160];
  char *input_hist[64];
  size_t input_hist_len;
  size_t input_hist_pos;
  bool connected;
};
bool agent_review(App *app);
extern volatile sig_atomic_t g_winch;
char *xstrdup(const char *s);
void *xrealloc(void *p, size_t n);
void secure_wipe(void *p, size_t n);
int cloexec_pipe(int fd[2]);
int64_t now_ms(void);
void buf_init(Buffer *b);
void buf_append_n(Buffer *b, const char *s, size_t n);
void buf_append(Buffer *b, const char *s);
void buf_append_c(Buffer *b, char c);
void buf_clear(Buffer *b);
void buf_free(Buffer *b);
void hist_init(History *h);
void hist_add(History *h, const char *role, const char *content);
void hist_free(History *h);
void hist_wipe(History *h);
void input_init(Input *in);
void input_clear(Input *in);
void input_free(Input *in);
char *input_take(Input *in);
void input_insert(Input *in, char c);
void input_reserve(Input *in, size_t need);
void input_delete(Input *in);
void input_backspace(Input *in);
void term_init(Term *t);
void term_size(Term *t);
void term_restore(Term *t);
void render(App *app);
extern bool web_mode;
extern volatile sig_atomic_t web_cancel;
void web_publish(App *app);
bool web_approve(const char *proposal);
void web_command_log(const char *data, size_t len, bool done);
int web_session(int argc, char **argv);
bool ollama_chat(App *app, Buffer *out);
bool check_conn(App *app);
void print_help(const char *prog);
int session(int argc, char **argv);

extern int private_port;
pid_t private_start(void);
void private_stop(pid_t pid);

extern int service_port;
bool service_detect(int port);

extern char *selected_model;
bool model_catalog(App *app, Buffer *body);
void switch_model(App *app, const char *arg);

bool files_init(void);
bool files_restore(void);
bool files_open(App *app, const char *arg);

extern const char SYSTEM_PROMPT[], QUERY_PROMPT[], EVIDENCE_PROMPT[];
const char *provider_name(int id);
void cloud_key(App *app, const char *arg);
bool cloud_select(App *app, const char *arg);
bool cloud_chat(App *app, Buffer *out);
void cloud_cleanup(void);

void vault_lock(void);
bool hidden_input(const char *, char *, size_t);
const char *vault_open(char[5][1024], bool);
bool vault_save(char[5][1024]);
int cloud_catalog(int, Buffer *);
void cloud_unlock(App *);

extern bool no_local;

bool device_enroll(int, const unsigned char[32]);
bool device_recover(int, unsigned char[32]);
bool vault_auto(char[5][1024]);
const char *vault_device(bool);
bool cloud_auto(void);
const char *cloud_web_unlock(const char *pass, const char *confirm, bool create);
const char *cloud_web_set_key(const char *provider, const char *key, bool save);
void cloud_web_lock(void);
bool cloud_web_vault_unlocked(void);
const char *vault_open_pass(char keys[5][1024], bool create, const char *pass,
                            const char *confirm);
bool vault_is_unlocked(void);

void project_map(int fd, Buffer *out);
const char *workspace_path(void);

void render_markdown(Buffer *, const char *, int, bool);

bool approve(App *, const char *);
bool search_web(App *, const char *);

bool browse_web(App *, const char *);

bool keyless_search(App *, const char *, bool, bool, const char *);

const char *web_name_match(const char *, const char *);
bool browse_first_result(App *, const char *, const char *);

int debug_web_cli(int, char **);

bool low_vram(void);
