#include "app.h"
#if defined(NIX_WINDOWS)
bool device_recover(int dir, unsigned char key[32]) {
  (void)dir;
  (void)key;
  return false;
}
bool device_enroll(int dir, const unsigned char key[32]) {
  (void)dir;
  (void)key;
  return false;
}
#else
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <sys/prctl.h>

static bool bound_header(int fd) {
  static const unsigned char scoped[16] = {0xef, 0x4a, 0xc1, 0x36, 0x79, 0xa9, 0x48, 0x0e,
                                           0xa7, 0xdb, 0x68, 0x89, 0x7f, 0x9f, 0x16, 0x5d};
  static const unsigned char scoped_pk[16] = {0xad, 0xbc, 0x4c, 0xa3, 0xef, 0xb6, 0x42, 0x01,
                                              0xba, 0x88, 0x1b, 0x6f, 0x2e, 0x40, 0x95, 0xea};
  unsigned char text[24], id[18];
  struct stat st;
  return !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
         !(st.st_mode & 077) && st.st_size >= 24 && st.st_size <= 65536 &&
         pread(fd, text, 24, 0) == 24 && EVP_DecodeBlock(id, text, 24) == 18 &&
         (!memcmp(id, scoped, 16) || !memcmp(id, scoped_pk, 16));
}

static bool helper(int input, int output, bool seal) {
  pid_t owner = getpid(), pid = fork();
  if (!pid) {
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != owner)
      _exit(1);
    int null = open("/dev/null", O_RDWR);
    if (null < 0 || dup2(input, 0) < 0 || dup2(output, 1) < 0 || dup2(null, 2) < 0)
      _exit(1);
    if (close_range(3, ~0U, 0))
      _exit(1);
    signal(SIGALRM, SIG_DFL);
    alarm(12);
    char *const env[] = {"PATH=/usr/bin:/bin", "LANG=C", NULL};
    char *const enc[] = {"systemd-creds",
                         "--user",
                         "--with-key=host+tpm2",
                         "--tpm2-pcrs=7",
                         "--name=nix-ai.vault",
                         "encrypt",
                         "-",
                         "-",
                         NULL};
    char *const dec[] = {"systemd-creds",
                         "--user",
                         "--name=nix-ai.vault",
                         "--newline=no",
                         "decrypt",
                         "-",
                         "-",
                         NULL};
    execve("/usr/bin/systemd-creds", seal ? enc : dec, env);
    _exit(1);
  }
  int status;
  if (pid < 0)
    return false;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      return false;
  return WIFEXITED(status) && !WEXITSTATUS(status);
}

static bool recover(int fd, unsigned char key[32]) {
  if (!bound_header(fd) || lseek(fd, 0, SEEK_SET) < 0)
    return false;
  int p[2];
  if (cloexec_pipe(p))
    return false;
  bool ok = helper(fd, p[1], false);
  close(p[1]);
  unsigned char buf[33];
  ssize_t n = read(p[0], buf, sizeof buf);
  close(p[0]);
  ok = ok && n == 32;
  if (ok)
    memcpy(key, buf, 32);
  secure_wipe(buf, sizeof buf);
  return ok;
}

bool device_recover(int dir, unsigned char key[32]) {
  int fd = openat(dir, "device.cred", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0)
    return false;
  bool ok = recover(fd, key);
  close(fd);
  return ok;
}

bool device_enroll(int dir, const unsigned char key[32]) {
  int p[2];
  if (cloexec_pipe(p))
    return false;
  bool ok = write(p[1], key, 32) == 32;
  close(p[1]);
  char tmp[64];
  snprintf(tmp, sizeof tmp, ".enroll-%ld", (long)getpid());
  int fd = openat(dir, tmp, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) {
    close(p[0]);
    return false;
  }
  unsigned char check[32] = {0};
  ok = ok && helper(p[0], fd, true) && recover(fd, check) &&
       CRYPTO_memcmp(check, key, 32) == 0 && !fsync(fd) &&
       !renameat(dir, tmp, dir, "device.cred") && !fsync(dir);
  secure_wipe(check, sizeof check);
  close(p[0]);
  close(fd);
  unlinkat(dir, tmp, 0);
  return ok;
}

#endif /* !NIX_WINDOWS */
