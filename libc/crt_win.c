/* process entry for Windows executables built with the built-in linker: C runtime comes from msvcrt.dll */
extern int __getmainargs(int *, char ***, char ***, int, void *);
extern void exit(int);
extern int main(int, char **, char **);
void _start(void) {
  int argc = 0, si[4] = {0, 0, 0, 0};
  char **argv = 0, **envp = 0;
  __getmainargs(&argc, &argv, &envp, 0, si);
  exit(main(argc, argv, envp));
}

/* C99 snprintf semantics (msvcrt's _vsnprintf neither terminates on truncation nor reports the full length) */
#include <stdarg.h>
extern int _vsnprintf(char *, unsigned long long, const char *, va_list);
extern void *malloc(unsigned long long);
extern void free(void *);
extern void *memcpy(void *, const void *, unsigned long long);
int vsnprintf(char *buf, unsigned long long n, const char *fmt, va_list ap) {
  unsigned long long cap = 512;
  for (;;) {
    va_list ap2;
    char *tmp = malloc(cap);
    int r;
    if (!tmp) return -1;
    va_copy(ap2, ap);
    r = _vsnprintf(tmp, cap, fmt, ap2);
    va_end(ap2);
    if (r >= 0 && (unsigned long long)r < cap) {
      if (n) { unsigned long long c = (unsigned long long)r < n - 1 ? (unsigned long long)r : n - 1; memcpy(buf, tmp, c); buf[c] = 0; }
      free(tmp);
      return r;
    }
    free(tmp);
    if (cap > (1ULL << 30)) return -1;
    cap *= 4;
  }
}
int snprintf(char *buf, unsigned long long n, const char *fmt, ...) {
  va_list ap; int r;
  va_start(ap, fmt); r = vsnprintf(buf, n, fmt, ap); va_end(ap);
  return r;
}

extern void Sleep(unsigned);
unsigned sleep(unsigned s) { Sleep(s * 1000); return 0; }
int usleep(unsigned u) { Sleep(u / 1000); return 0; }
