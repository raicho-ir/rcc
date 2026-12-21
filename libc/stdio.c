/* buffered stdio */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include "internal.h"

struct _IO_FILE {
  int fd, flags, mode;       /* mode: _IOFBF/_IOLBF/_IONBF */
  unsigned char *buf; size_t size, rpos, rlen, wlen;
  int err, eof, ungot, owned;
  struct _IO_FILE *next;
};
#define F_READ 1
#define F_WRITE 2
#define F_APPEND 4
#define F_RDACT 8
#define F_WRACT 16
#define F_MEM 32

static FILE f_in = { 0, F_READ, _IOFBF, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0 };
static FILE f_out = { 1, F_WRITE, _IOFBF, 0, 0, 0, 0, 0, 0, 0, -1, 0, &f_in };
static FILE f_err = { 2, F_WRITE, _IONBF, 0, 0, 0, 0, 0, 0, 0, -1, 0, &f_out };
FILE *stdin = &f_in, *stdout = &f_out, *stderr = &f_err;
static FILE *all_files = &f_err;

static int ensure_buf(FILE *f) {
  if (f->buf) return 0;
  f->size = f->mode == _IONBF ? 1 : BUFSIZ;
  f->buf = malloc(f->size);
  if (!f->buf) { f->err = 1; return -1; }
  f->owned = 1;
  return 0;
}

static int flush_w(FILE *f) {
  size_t off = 0;
  if (!(f->flags & F_WRACT) || !f->wlen) { f->wlen = 0; return 0; }
  while (off < f->wlen) {
    ssize_t r = write(f->fd, f->buf + off, f->wlen - off);
    if (r < 0) { if (errno == EINTR) continue; f->err = 1; f->wlen = 0; return -1; }
    off += (size_t)r;
  }
  f->wlen = 0;
  return 0;
}

static int to_write(FILE *f) {
  if (!(f->flags & F_WRITE)) { f->err = 1; errno = EBADF; return -1; }
  if (f->flags & F_RDACT) {
    if (f->rlen > f->rpos) lseek(f->fd, -(long)(f->rlen - f->rpos), 1);
    f->rpos = f->rlen = 0; f->flags &= ~F_RDACT;
  }
  if (ensure_buf(f)) return -1;
  f->flags |= F_WRACT;
  return 0;
}
static int to_read(FILE *f) {
  if (!(f->flags & F_READ)) { f->err = 1; errno = EBADF; return -1; }
  if (f->flags & F_WRACT) { if (flush_w(f)) return -1; f->flags &= ~F_WRACT; }
  if (ensure_buf(f)) return -1;
  f->flags |= F_RDACT;
  return 0;
}

int fflush(FILE *f) {
  int r = 0;
  if (!f) { for (f = all_files; f; f = f->next) if (fflush(f)) r = -1; return r; }
  if (f->flags & F_WRACT) return flush_w(f);
  if ((f->flags & F_RDACT) && f->rlen > f->rpos) { lseek(f->fd, -(long)(f->rlen - f->rpos), 1); f->rpos = f->rlen = 0; }
  return 0;
}
void __stdio_flush_all(void) { fflush(0); }

int fputc(int c, FILE *f) {
  unsigned char ch = (unsigned char)c;
  if (!(f->flags & F_WRACT) && to_write(f)) return EOF;
  if (f->wlen >= f->size && flush_w(f)) return EOF;
  f->buf[f->wlen++] = ch;
  if (f->mode == _IONBF || (f->mode == _IOLBF && ch == '\n')) { if (flush_w(f)) return EOF; }
  return ch;
}
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
size_t fwrite(const void *p, size_t sz, size_t n, FILE *f) {
  const unsigned char *s = p;
  size_t tot = sz * n, i;
  if (!tot) return 0;
  if (!(f->flags & F_WRACT) && to_write(f)) return 0;
  if (f->mode == _IOFBF) {
    while (tot) {
      size_t room = f->size - f->wlen, c = tot < room ? tot : room;
      if (!room) { if (flush_w(f)) break; continue; }
      memcpy(f->buf + f->wlen, s, c);
      f->wlen += c; s += c; tot -= c;
    }
    return (sz * n - tot) / sz;
  }
  for (i = 0; i < tot; i++) if (fputc(s[i], f) == EOF) return i / sz;
  return n;
}
int fputs(const char *s, FILE *f) { size_t l = strlen(s); return fwrite(s, 1, l, f) == l ? 0 : EOF; }
int puts(const char *s) { if (fputs(s, stdout) == EOF) return EOF; return fputc('\n', stdout) == EOF ? EOF : 0; }

static int fill(FILE *f) {
  ssize_t r;
  if (!(f->flags & F_RDACT) && to_read(f)) return -1;
  if (f == stdin) fflush(stdout);
  for (;;) {
    r = read(f->fd, f->buf, f->size);
    if (r < 0 && errno == EINTR) continue;
    break;
  }
  if (r < 0) { f->err = 1; return -1; }
  if (r == 0) { f->eof = 1; return -1; }
  f->rpos = 0; f->rlen = (size_t)r;
  return 0;
}
int fgetc(FILE *f) {
  if (f->ungot >= 0) { int c = f->ungot; f->ungot = -1; return c; }
  if (f->rpos >= f->rlen || !(f->flags & F_RDACT)) {
    if (!(f->flags & F_RDACT)) { f->rpos = f->rlen = 0; }
    if (f->rpos >= f->rlen && fill(f)) return EOF;
  }
  return f->buf[f->rpos++];
}
int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }
int ungetc(int c, FILE *f) { if (c == EOF || f->ungot >= 0) return EOF; f->ungot = c & 255; f->eof = 0; return c & 255; }
size_t fread(void *p, size_t sz, size_t n, FILE *f) {
  unsigned char *d = p;
  size_t tot = sz * n, got = 0;
  if (!tot) return 0;
  while (got < tot) {
    int c;
    if (f->ungot >= 0 || f->rpos >= f->rlen || !(f->flags & F_RDACT)) {
      c = fgetc(f);
      if (c == EOF) break;
      d[got++] = (unsigned char)c;
      continue;
    }
    { size_t av = f->rlen - f->rpos, c2 = tot - got < av ? tot - got : av; memcpy(d + got, f->buf + f->rpos, c2); f->rpos += c2; got += c2; }
  }
  return got / sz;
}
char *fgets(char *s, int n, FILE *f) {
  int i = 0, c;
  if (n <= 0) return 0;
  while (i < n - 1) {
    c = fgetc(f);
    if (c == EOF) break;
    s[i++] = (char)c;
    if (c == '\n') break;
  }
  if (!i) return 0;
  s[i] = 0;
  return s;
}

int fseek(FILE *f, long off, int wh) {
  if (fflush(f)) return -1;
  if (f->ungot >= 0) { f->ungot = -1; if (wh == 1) off--; }
  if (f->flags & F_RDACT) {
    if (wh == 1) off -= (long)(f->rlen - f->rpos);
    f->rpos = f->rlen = 0; f->flags &= ~F_RDACT;
  }
  f->eof = 0;
  return lseek(f->fd, off, wh) < 0 ? -1 : 0;
}
long ftell(FILE *f) {
  long p = lseek(f->fd, 0, 1);
  if (p < 0) return -1;
  if (f->flags & F_WRACT) p += (long)f->wlen;
  if (f->flags & F_RDACT) p -= (long)(f->rlen - f->rpos);
  if (f->ungot >= 0) p--;
  return p;
}
void rewind(FILE *f) { fseek(f, 0, 0); f->err = 0; }
int feof(FILE *f) { return f->eof; }
int ferror(FILE *f) { return f->err; }
void clearerr(FILE *f) { f->err = f->eof = 0; }
int fileno(FILE *f) { return f->fd; }

int setvbuf(FILE *f, char *buf, int mode, size_t size) {
  f->mode = mode;
  if (buf && size) { f->buf = (unsigned char *)buf; f->size = size; f->owned = 0; }
  else if (mode == _IONBF) f->size = f->buf ? 1 : 0;
  return 0;
}
void setbuf(FILE *f, char *b) { setvbuf(f, b, b ? _IOFBF : _IONBF, BUFSIZ); }

FILE *fopen(const char *path, const char *mode) {
  int fl = 0, of, fd;
  const char *m = mode;
  FILE *f;
  int plus = strchr(mode, '+') != 0;
  if (*m == 'r') { of = plus ? O_RDWR : O_RDONLY; fl = F_READ | (plus ? F_WRITE : 0); }
  else if (*m == 'w') { of = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC; fl = F_WRITE | (plus ? F_READ : 0); }
  else if (*m == 'a') { of = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND; fl = F_WRITE | F_APPEND | (plus ? F_READ : 0); }
  else { errno = EINVAL; return 0; }
  if (strchr(mode, 'x')) of |= O_EXCL;
  fd = open(path, of | O_CLOEXEC, 0666);
  if (fd < 0) return 0;
  f = calloc(1, sizeof *f);
  if (!f) { close(fd); return 0; }
  f->fd = fd; f->flags = fl; f->mode = _IOFBF; f->ungot = -1;
  f->next = all_files; all_files = f;
  return f;
}
FILE *fdopen(int fd, const char *mode) {
  FILE *f = calloc(1, sizeof *f);
  if (!f) return 0;
  f->fd = fd; f->mode = _IOFBF; f->ungot = -1;
  f->flags = (*mode == 'r' ? F_READ : F_WRITE) | (strchr(mode, '+') ? F_READ | F_WRITE : 0);
  f->next = all_files; all_files = f;
  return f;
}
int fclose(FILE *f) {
  FILE **pp;
  int r = fflush(f);
  if (close(f->fd) < 0) r = EOF;
  for (pp = &all_files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; break; }
  if (f->owned) free(f->buf);
  if (f != &f_in && f != &f_out && f != &f_err) free(f);
  return r ? EOF : 0;
}
FILE *tmpfile(void) {
  char name[] = "/tmp/rccXXXXXX";
  FILE *f;
  unsigned long long v = (unsigned long long)getpid() * 2654435761ull + (unsigned long long)rand();
  int i;
  for (i = 0; i < 6; i++) { name[8 + i] = (char)('a' + v % 26); v /= 26; }
  f = fopen(name, "w+");
  if (f) unlink(name);
  return f;
}
int mkstemp(char *t) {
  size_t l = strlen(t), i;
  unsigned long long v = (unsigned long long)getpid() * 2654435761ull + (unsigned long long)rand();
  if (l < 6) { errno = EINVAL; return -1; }
  for (i = 0; i < 6; i++) { t[l - 6 + i] = (char)('a' + v % 26); v /= 26; }
  return open(t, O_RDWR | O_CREAT | O_EXCL, 0600);
}
void perror(const char *s) {
  if (s && *s) { fputs(s, stderr); fputs(": ", stderr); }
  fputs(strerror(errno), stderr);
  fputc('\n', stderr);
}

/* the stdout buffer is line buffered on terminals */
void __stdio_init(void) { if (isatty(1)) f_out.mode = _IOLBF; }
