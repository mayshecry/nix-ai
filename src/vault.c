#include "app.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/file.h>
#include <poll.h>

#define BYTES (5 * 1024)
static unsigned char derived[32], salt[16];
static int dirfd_v = -1, guard = -1;
static bool unlocked;
typedef struct {
  unsigned char magic[4], salt[16], nonce[12], data[BYTES], tag[16];
} Box;

bool hidden_input(const char *prompt, char *out, size_t cap) {
  printf(T_SURFACE "\033[2J\033[H" T_BADGE " N " T_SURFACE
                   "  Credentials\n\n  %s\n  hidden input · Enter confirms · Esc cancels\n",
         prompt);
  fflush(stdout);
  size_t n = 0;
  while (1) {
    struct pollfd p = {.fd = 0, .events = POLLIN};
    unsigned char c;
    if (poll(&p, 1, -1) < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (read(0, &c, 1) != 1 || c == 27 || c == 3 || c == 4)
      break;
    if (c == '\r' || c == '\n') {
      out[n] = 0;
      return n > 0;
    }
    if (c == 127 || c == 8) {
      if (n)
        out[--n] = 0;
      continue;
    }
    if (c < 32 || n + 1 >= cap)
      break;
    out[n++] = (char)c;
  }
  tcflush(0, TCIFLUSH);
  secure_wipe(out, cap);
  return false;
}

void vault_lock(void) {
  unlocked = false;
  secure_wipe(derived, sizeof derived);
  if (guard >= 0)
    close(guard);
  if (dirfd_v >= 0)
    close(dirfd_v);
  guard = dirfd_v = -1;
}
static bool private_fd(int fd, bool directory) {
  struct stat s;
  return fd >= 0 && !fstat(fd, &s) && s.st_uid == geteuid() && !(s.st_mode & 077) &&
         (directory ? S_ISDIR(s.st_mode) : S_ISREG(s.st_mode));
}
static bool crypt_box(Box *b, char *plain, bool encrypt) {
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  int n = 0, end = 0;
  unsigned char *dst = encrypt ? b->data : (unsigned char *)plain;
  const unsigned char *src = encrypt ? (unsigned char *)plain : b->data;
  bool ok = ctx &&
            EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), NULL, derived, b->nonce, encrypt) == 1 &&
            EVP_CipherUpdate(ctx, NULL, &n, b->magic, 4) == 1 &&
            EVP_CipherUpdate(ctx, dst, &n, src, BYTES) == 1 && n == BYTES &&
            (encrypt || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, b->tag) == 1) &&
            EVP_CipherFinal_ex(ctx, dst + n, &end) == 1 &&
            (!encrypt || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, b->tag) == 1);
  EVP_CIPHER_CTX_free(ctx);
  return ok;
}
static const char *open_mode(char keys[5][1024], bool create, bool automatic,
                             const char *pass_input, const char *confirm_input) {
  if (unlocked)
    return NULL;
  const char *error =
      "Cannot access private ~/.nix-ai vault (permissions or another unlocked session)";
  const char *home = getenv("HOME");
  if (!home || *home != '/')
    return error;
  int base = open(home, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
  if (base < 0)
    return error;
  if (create)
    mkdirat(base, ".nix-ai", 0700);
  dirfd_v = openat(base, ".nix-ai", O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  close(base);
  char pass[512] = {0}, again[512] = {0}, plain[BYTES] = {0};
  Box box = {0};
  if (!private_fd(dirfd_v, true))
    goto fail;
  if (automatic && faccessat(dirfd_v, "device.cred", F_OK, AT_SYMLINK_NOFOLLOW))
    goto fail;
  guard = openat(dirfd_v, "vault.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC,
                 0600);
  if (!private_fd(guard, false) || flock(guard, LOCK_EX | LOCK_NB))
    goto fail;
  int fd = openat(dirfd_v, "keys.enc", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  bool exists = fd >= 0;
  if (exists) {
    struct stat st;
    bool ok = private_fd(fd, false) && !fstat(fd, &st) && st.st_size == sizeof box &&
              read(fd, &box, sizeof box) == sizeof box && !memcmp(box.magic, "NKV1", 4);
    close(fd);
    if (!ok)
      goto fail;
    memcpy(salt, box.salt, 16);
  } else if (errno != ENOENT || !create || RAND_bytes(salt, 16) != 1) {
    error = "No readable vault. Use /key PROVIDER to create one.";
    goto fail;
  }
  error = "Vault remains locked; nothing changed";
  if (automatic) {
    if (!exists || !device_recover(dirfd_v, derived))
      goto fail;
  } else {
    if (pass_input) {
      if (strlen(pass_input) >= sizeof pass)
        goto fail;
      snprintf(pass, sizeof pass, "%s", pass_input);
    } else if (!hidden_input(exists ? "Unlock vault: passphrase"
                                    : "Create vault: new passphrase (at least 12 characters)",
                             pass, sizeof pass))
      goto fail;
    if (!exists) {
      bool confirmed = false;
      if (confirm_input) {
        if (strlen(confirm_input) < sizeof again)
          snprintf(again, sizeof again, "%s", confirm_input);
        confirmed = strlen(confirm_input) < sizeof again;
      } else
        confirmed = hidden_input("Confirm new passphrase", again, sizeof again);
      if (strlen(pass) < 12 || !confirmed || strcmp(again, pass))
        goto fail;
    }
    if (EVP_PBE_scrypt(pass, strlen(pass), salt, 16, 32768, 8, 1, 64ULL * 1024 * 1024, derived,
                       32) != 1)
      goto fail;
  }
  if (exists) {
    if (!crypt_box(&box, plain, false)) {
      error = "Wrong passphrase or damaged vault; nothing changed";
      goto fail;
    }
    memcpy(keys, plain, BYTES);
  }
  unlocked = true;
  error = NULL;
fail:
  secure_wipe(pass, sizeof pass);
  secure_wipe(again, sizeof again);
  secure_wipe(plain, sizeof plain);
  if (error)
    vault_lock();
  return error;
}
bool vault_save(char keys[5][1024]) {
  Box b = {0};
  memcpy(b.magic, "NKV1", 4);
  memcpy(b.salt, salt, 16);
  if (!unlocked || RAND_bytes(b.nonce, 12) != 1 || !crypt_box(&b, (char *)keys, true))
    return false;
  char name[48];
  snprintf(name, sizeof name, ".tmp-%ld-%02x%02x", (long)getpid(), b.nonce[0], b.nonce[1]);
  int fd = openat(dirfd_v, name, O_CREAT | O_EXCL | O_CLOEXEC | O_WRONLY | O_NOFOLLOW, 0600);
  if (fd < 0)
    return false;
  bool ok = write(fd, &b, sizeof b) == sizeof b && !fsync(fd);
  if (close(fd))
    ok = false;
  if (ok)
    ok = !renameat(dirfd_v, name, dirfd_v, "keys.enc");
  if (ok)
    ok = !fsync(dirfd_v);
  else
    unlinkat(dirfd_v, name, 0);
  return ok;
}

const char *vault_open(char keys[5][1024], bool create) {
  return open_mode(keys, create, false, NULL, NULL);
}
const char *vault_open_pass(char keys[5][1024], bool create, const char *pass,
                            const char *confirm) {
  return open_mode(keys, create, false, pass, confirm);
}
bool vault_auto(char keys[5][1024]) {
  return !open_mode(keys, false, true, NULL, NULL);
}
bool vault_is_unlocked(void) {
  return unlocked;
}
const char *vault_device(bool enable) {
  if (!unlocked)
    return "Unlock the vault with /unlock first";
  if (enable) {
#if defined(NIX_WINDOWS)
    return "Device auto-unlock is unsupported on Windows; passphrase unlock remains available";
#else
    return device_enroll(dirfd_v, derived) ? "Device auto-unlock enabled"
                                           : "Enrollment failed: user-scoped TPM2 sealing "
                                             "unavailable. Passphrase still works.";
#endif
  }
  return (!unlinkat(dirfd_v, "device.cred", 0) || errno == ENOENT) && !fsync(dirfd_v)
             ? "Device auto-unlock disabled"
             : "Could not remove device credential";
}
