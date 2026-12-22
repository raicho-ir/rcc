/* more POSIX: ids, exec, stat, directories, mmap, signals, sockets, getopt, locale, err */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/utsname.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <getopt.h>
#include <locale.h>
#include <err.h>
#include "internal.h"

int getuid(void) { return (int)SYS1(SYS_getuid, 0); }
int geteuid(void) { return (int)SYS1(SYS_geteuid, 0); }
int getgid(void) { return (int)SYS1(SYS_getgid, 0); }
int getegid(void) { return (int)SYS1(SYS_getegid, 0); }

int execv(const char *p, char *const *a) { return execve(p, a, environ); }
int execvp(const char *file, char *const *argv) {
  const char *path, *s;
  char buf[4096];
  int eacces = 0;
  if (strchr(file, '/')) return execve(file, argv, environ);
  path = getenv("PATH"); if (!path) path = "/usr/local/bin:/usr/bin:/bin";
  for (s = path; ; ) {
    const char *e = strchr(s, ':');
    size_t l = e ? (size_t)(e - s) : strlen(s);
    if (l + strlen(file) + 2 < sizeof buf) {
      memcpy(buf, s, l); if (l) buf[l++] = '/'; strcpy(buf + l, file);
      execve(buf, argv, environ);
      if (errno == 13) eacces = 1; else if (errno != 2 && errno != 20) return -1;
    }
    if (!e) break;
    s = e + 1;
  }
  if (eacces) errno = 13;
  return -1;
}
int wait(int *st) { return waitpid(-1, st, 0); }

int fcntl(int fd, int cmd, ...) { va_list ap; long a; va_start(ap, cmd); a = va_arg(ap, long); va_end(ap); return (int)SYSRET(SYS3(SYS_fcntl, fd, cmd, a)); }
int ioctl(int fd, unsigned long req, ...) { va_list ap; long a; va_start(ap, req); a = va_arg(ap, long); va_end(ap); return (int)SYSRET(SYS3(SYS_ioctl, fd, req, a)); }

int fstat(int fd, struct stat *st) {
#ifdef RCC_GENERIC_SYS
  return (int)SYSRET(SYS2(SYS_fstat, fd, st));
#else
  return (int)SYSRET(SYS2(SYS_fstat, fd, st));
#endif
}
int stat(const char *p, struct stat *st) {
#ifdef RCC_GENERIC_SYS
  return (int)SYSRET(SYS4(SYS_newfstatat, -100, p, st, 0));
#else
  return (int)SYSRET(SYS2(SYS_stat, p, st));
#endif
}
int lstat(const char *p, struct stat *st) {
#ifdef RCC_GENERIC_SYS
  return (int)SYSRET(SYS4(SYS_newfstatat, -100, p, st, 0x100));
#else
  return (int)SYSRET(SYS2(SYS_lstat, p, st));
#endif
}

struct DIR { int fd; int pos, len; char buf[2048]; struct dirent cur; };
DIR *opendir(const char *p) {
  int fd = open(p, 0);
  DIR *d;
  if (fd < 0) return 0;
  d = malloc(sizeof *d);
  if (!d) { close(fd); return 0; }
  d->fd = fd; d->pos = d->len = 0;
  return d;
}
struct dirent *readdir(DIR *d) {
  for (;;) {
    char *r;
    if (d->pos >= d->len) {
      long n = SYSRET(SYS3(SYS_getdents64, d->fd, d->buf, sizeof d->buf));
      if (n <= 0) return 0;
      d->len = (int)n; d->pos = 0;
    }
    r = d->buf + d->pos;
    d->cur.d_ino = *(unsigned long *)r;
    d->cur.d_off = *(long *)(r + 8);
    d->cur.d_reclen = *(unsigned short *)(r + 16);
    d->cur.d_type = *(unsigned char *)(r + 18);
    strncpy(d->cur.d_name, r + 19, 255); d->cur.d_name[255] = 0;
    d->pos += d->cur.d_reclen;
    return &d->cur;
  }
}
int closedir(DIR *d) { int r = close(d->fd); free(d); return r; }
void rewinddir(DIR *d) { lseek(d->fd, 0, 0); d->pos = d->len = 0; }

void *mmap(void *a, size_t n, int prot, int fl, int fd, long off) {
  long r = SYS6(SYS_mmap, a, n, prot, fl, fd, off);
  if (r < 0 && r > -4096) { errno = (int)-r; return (void *)-1; }
  return (void *)r;
}
int munmap(void *a, size_t n) { return (int)SYSRET(SYS2(SYS_munmap, a, n)); }
int mprotect(void *a, size_t n, int prot) { return (int)SYSRET(SYS3(SYS_mprotect, a, n, prot)); }

int uname(struct utsname *u) { return (int)SYSRET(SYS1(SYS_uname, u)); }
int gethostname(char *b, size_t n) {
  struct utsname u;
  if (uname(&u) < 0) return -1;
  strncpy(b, u.nodename, n); if (n) b[n - 1] = 0;
  return 0;
}
long sysconf(int n) {
  switch (n) {
    case 2: return 100;      /* _SC_CLK_TCK */
    case 4: return 1024;     /* _SC_OPEN_MAX */
    case 30: return 4096;    /* _SC_PAGESIZE */
    case 83: case 84: return 1; /* _SC_NPROCESSORS_CONF / ONLN */
  }
  errno = 22; return -1;
}
unsigned alarm(unsigned s) { long v[4] = {0, 0, (long)s, 0}; long old[4] = {0, 0, 0, 0}; SYS3(SYS_setitimer, 0, v, old); return (unsigned)old[2]; }

/* signal sets and sigaction */
int sigemptyset(sigset_t *s) { *s = 0; return 0; }
int sigfillset(sigset_t *s) { *s = ~0UL; return 0; }
int sigaddset(sigset_t *s, int n) { if (n < 1 || n > 64) { errno = 22; return -1; } *s |= 1UL << (n - 1); return 0; }
int sigdelset(sigset_t *s, int n) { if (n < 1 || n > 64) { errno = 22; return -1; } *s &= ~(1UL << (n - 1)); return 0; }
int sigismember(const sigset_t *s, int n) { return n >= 1 && n <= 64 && ((*s >> (n - 1)) & 1); }
int sigprocmask(int how, const sigset_t *set, sigset_t *old) { return (int)SYSRET(SYS4(SYS_rt_sigprocmask, how, set, old, 8)); }
struct ksa { void (*handler)(int); unsigned long flags; void (*restorer)(void); unsigned long mask; };
#if defined(__x86_64__)
extern void __restore_rt(void);
#endif
int sigaction(int sig, const struct sigaction *sa, struct sigaction *old) {
  struct ksa k, o;
  long r;
  memset(&k, 0, sizeof k);
  if (sa) {
    k.handler = sa->sa_handler; k.flags = (unsigned long)(unsigned)sa->sa_flags; k.mask = sa->sa_mask;
#if defined(__x86_64__)
    k.flags |= 0x04000000; k.restorer = __restore_rt;
#endif
  }
  r = SYSRET(SYS4(SYS_rt_sigaction, sig, sa ? &k : 0, old ? &o : 0, 8));
  if (r < 0) return -1;
  if (old) { old->sa_handler = o.handler; old->sa_flags = (int)o.flags & ~0x04000000; old->sa_mask = o.mask; }
  return 0;
}

/* sockets */
int socket(int d, int t, int p) { return (int)SYSRET(SYS3(SYS_socket, d, t, p)); }
int bind(int fd, const struct sockaddr *a, unsigned l) { return (int)SYSRET(SYS3(SYS_bind, fd, a, l)); }
int listen(int fd, int n) { return (int)SYSRET(SYS2(SYS_listen, fd, n)); }
int accept(int fd, struct sockaddr *a, unsigned *l) { return (int)SYSRET(SYS3(SYS_accept, fd, a, l)); }
int connect(int fd, const struct sockaddr *a, unsigned l) { return (int)SYSRET(SYS3(SYS_connect, fd, a, l)); }
int getsockname(int fd, struct sockaddr *a, unsigned *l) { return (int)SYSRET(SYS3(SYS_getsockname, fd, a, l)); }
int setsockopt(int fd, int lv, int n, const void *v, unsigned l) { return (int)SYSRET(SYS6(SYS_setsockopt, fd, lv, n, v, l, 0)); }
int getsockopt(int fd, int lv, int n, void *v, unsigned *l) { return (int)SYSRET(SYS6(SYS_getsockopt, fd, lv, n, v, l, 0)); }
int shutdown(int fd, int h) { return (int)SYSRET(SYS2(SYS_shutdown, fd, h)); }
ssize_t sendto(int fd, const void *b, size_t n, int fl, const struct sockaddr *a, unsigned l) { return SYSRET(SYS6(SYS_sendto, fd, b, n, fl, a, l)); }
ssize_t recvfrom(int fd, void *b, size_t n, int fl, struct sockaddr *a, unsigned *l) { return SYSRET(SYS6(SYS_recvfrom, fd, b, n, fl, a, l)); }
ssize_t send(int fd, const void *b, size_t n, int fl) { return sendto(fd, b, n, fl, 0, 0); }
ssize_t recv(int fd, void *b, size_t n, int fl) { return recvfrom(fd, b, n, fl, 0, 0); }
unsigned short htons(unsigned short x) { return (unsigned short)(x << 8 | x >> 8); }
unsigned short ntohs(unsigned short x) { return htons(x); }
unsigned htonl(unsigned x) { return x << 24 | (x & 0xff00) << 8 | (x >> 8 & 0xff00) | x >> 24; }
unsigned ntohl(unsigned x) { return htonl(x); }
unsigned inet_addr(const char *s) {
  unsigned v = 0; int i;
  for (i = 0; i < 4; i++) {
    char *e; unsigned long p = strtoul(s, &e, 10);
    if (e == s || p > 255) return 0xffffffffu;
    v |= (unsigned)p << (8 * i);
    if (i < 3) { if (*e != '.') return 0xffffffffu; s = e + 1; } else if (*e) return 0xffffffffu;
  }
  return v;
}
char *inet_ntoa(struct in_addr a) {
  static char b[16];
  unsigned v = a.s_addr;
  snprintf(b, sizeof b, "%u.%u.%u.%u", v & 255, v >> 8 & 255, v >> 16 & 255, v >> 24);
  return b;
}
int inet_pton(int af, const char *s, void *dst) {
  unsigned v;
  if (af != 2) { errno = 97; return -1; }
  v = inet_addr(s);
  if (v == 0xffffffffu && strcmp(s, "255.255.255.255")) return 0;
  memcpy(dst, &v, 4); return 1;
}
const char *inet_ntop(int af, const void *src, char *dst, unsigned n) {
  struct in_addr a; char *r;
  if (af != 2) { errno = 97; return 0; }
  memcpy(&a.s_addr, src, 4); r = inet_ntoa(a);
  if (strlen(r) + 1 > n) { errno = 28; return 0; }
  strcpy(dst, r); return dst;
}

/* getopt */
char *optarg; int optind = 1, opterr = 1, optopt;
static int optpos;
static int getopt_core(int argc, char *const *argv, const char *os, const struct option *lo, int *li, int longonly) {
  char *a;
  optarg = 0;
  if (optind >= argc || !argv[optind]) return -1;
  a = argv[optind];
  if (!optpos) {
    if (a[0] != '-' || !a[1]) return -1;
    if (!strcmp(a, "--")) { optind++; return -1; }
    if (lo && (a[1] == '-' || longonly)) {
      const char *nm = a + (a[1] == '-' ? 2 : 1), *eq = strchr(nm, '=');
      size_t nl = eq ? (size_t)(eq - nm) : strlen(nm);
      int i, hit = -1;
      for (i = 0; lo[i].name; i++) if (!strncmp(lo[i].name, nm, nl)) { if (strlen(lo[i].name) == nl) { hit = i; break; } if (hit < 0) hit = i; }
      if (hit >= 0) {
        optind++;
        if (li) *li = hit;
        if (lo[hit].has_arg) {
          if (eq) optarg = (char *)eq + 1;
          else if (lo[hit].has_arg == 1) {
            if (optind >= argc) { if (opterr) fprintf(stderr, "%s: option '--%s' requires an argument\n", argv[0], lo[hit].name); optopt = lo[hit].val; return os[0] == ':' ? ':' : '?'; }
            optarg = argv[optind++];
          }
        }
        if (lo[hit].flag) { *lo[hit].flag = lo[hit].val; return 0; }
        return lo[hit].val;
      }
      if (a[1] == '-') { optind++; if (opterr) fprintf(stderr, "%s: unrecognized option '%s'\n", argv[0], a); optopt = 0; return '?'; }
    }
    optpos = 1;
  }
  {
    int c = a[optpos++];
    const char *p = c == ':' ? 0 : strchr(os[0] == '+' || os[0] == '-' ? os + 1 : os, c);
    if (!a[optpos]) { optind++; optpos = 0; }
    if (!p) { optopt = c; if (opterr) fprintf(stderr, "%s: invalid option -- '%c'\n", argv[0], c); return '?'; }
    if (p[1] == ':') {
      if (optpos) { optarg = a + optpos; optind++; optpos = 0; }
      else if (p[2] == ':') optarg = 0;
      else if (optind < argc) optarg = argv[optind++];
      else { optopt = c; if (opterr) fprintf(stderr, "%s: option requires an argument -- '%c'\n", argv[0], c); return os[0] == ':' ? ':' : '?'; }
    }
    return c;
  }
}
int getopt(int argc, char *const *argv, const char *os) { return getopt_core(argc, argv, os, 0, 0, 0); }
int getopt_long(int argc, char *const *argv, const char *os, const struct option *lo, int *li) { return getopt_core(argc, argv, os, lo, li, 0); }
int getopt_long_only(int argc, char *const *argv, const char *os, const struct option *lo, int *li) { return getopt_core(argc, argv, os, lo, li, 1); }

/* locale: only the "C" locale */
char *setlocale(int cat, const char *l) { (void)cat; if (!l || !*l || !strcmp(l, "C") || !strcmp(l, "POSIX")) return "C"; return 0; }
struct lconv *localeconv(void) {
  static struct lconv lc = {".", "", "", "", "", "", "", "", "", ""};
  return &lc;
}

/* err.h */
static void vwarn_(int withe, const char *fmt, va_list ap) {
  { extern const char *__progname; fprintf(stderr, "%s: ", __progname); }
  if (fmt) { vfprintf(stderr, fmt, ap); if (withe) fputs(": ", stderr); }
  if (withe) fputs(strerror(errno), stderr);
  fputc('\n', stderr);
}
void warn(const char *f, ...) { va_list ap; va_start(ap, f); vwarn_(1, f, ap); va_end(ap); }
void warnx(const char *f, ...) { va_list ap; va_start(ap, f); vwarn_(0, f, ap); va_end(ap); }
void err(int c, const char *f, ...) { va_list ap; va_start(ap, f); vwarn_(1, f, ap); va_end(ap); exit(c); }
void errx(int c, const char *f, ...) { va_list ap; va_start(ap, f); vwarn_(0, f, ap); va_end(ap); exit(c); }
