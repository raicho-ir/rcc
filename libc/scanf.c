/* formatted input and strtod */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include <errno.h>

static double p10(int e) {
  double r = 1, b = 10;
  int neg = e < 0;
  if (neg) e = -e;
  while (e) { if (e & 1) r *= b; b *= b; e >>= 1; }
  return neg ? 1 / r : r;
}

double strtod(const char *s, char **end) {
  const char *p = s, *start;
  int neg = 0, any = 0, dexp = 0, ex = 0;
  unsigned long long m = 0;
  int nd = 0;
  double v;
  while (isspace((unsigned char)*p)) p++;
  if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
  start = p;
  if ((p[0] == 'i' || p[0] == 'I') && (p[1] == 'n' || p[1] == 'N') && (p[2] == 'f' || p[2] == 'F')) {
    p += 3;
    if (!strncasecmp(p, "inity", 5)) p += 5;
    if (end) *end = (char *)p;
    return neg ? -__builtin_huge_val() : __builtin_huge_val();
  }
  if ((p[0] == 'n' || p[0] == 'N') && (p[1] == 'a' || p[1] == 'A') && (p[2] == 'n' || p[2] == 'N')) {
    if (end) *end = (char *)(p + 3);
    return __builtin_nan("");
  }
  if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { /* hexadecimal float */
    double r = 0; int e2 = 0, seen = 0;
    p += 2;
    while (isxdigit((unsigned char)*p)) { r = r * 16 + (isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10)); p++; seen = 1; }
    if (*p == '.') { p++; while (isxdigit((unsigned char)*p)) { r = r * 16 + (isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10)); e2 -= 4; p++; seen = 1; } }
    if (!seen) { if (end) *end = (char *)s; return 0; }
    if (*p == 'p' || *p == 'P') { char *q; long x = strtol(p + 1, &q, 10); if (q != p + 1) { e2 += (int)x; p = q; } }
    if (end) *end = (char *)p;
    r = ldexp(r, e2);
    return neg ? -r : r;
  }
  for (;; p++) {
    if (isdigit((unsigned char)*p)) {
      any = 1;
      if (nd < 19) { m = m * 10 + (unsigned)(*p - '0'); if (m) nd++; } else dexp++;
    } else break;
  }
  if (*p == '.') {
    p++;
    for (;; p++) {
      if (!isdigit((unsigned char)*p)) break;
      any = 1;
      if (nd < 19) { m = m * 10 + (unsigned)(*p - '0'); if (m) nd++; dexp--; }
    }
  }
  if (!any) { if (end) *end = (char *)s; return 0; }
  if (*p == 'e' || *p == 'E') {
    const char *q = p + 1;
    int en = 0, ee = 0;
    if (*q == '-') { en = 1; q++; } else if (*q == '+') q++;
    if (isdigit((unsigned char)*q)) {
      while (isdigit((unsigned char)*q)) { if (ee < 100000) ee = ee * 10 + (*q - '0'); q++; }
      ex = en ? -ee : ee;
      p = q;
    }
  }
  (void)start;
  if (end) *end = (char *)p;
  ex += dexp;
  if (m == 0) v = 0;
  else if (ex > 330) v = __builtin_huge_val();
  else if (ex < -340 - 20) v = 0;
  else if (ex >= -22 && ex <= 22) v = ex < 0 ? (double)m / p10(-ex) : (double)m * p10(ex);
  else if (ex < -300) v = ((double)m / p10(-ex - 300)) / p10(300);
  else v = (double)m * p10(ex);
  if (v == __builtin_huge_val()) errno = ERANGE;
  return neg ? -v : v;
}
float strtof(const char *s, char **e) { return (float)strtod(s, e); }
double atof(const char *s) { return strtod(s, 0); }

/* generic reader over a string or a FILE */
typedef struct { const char *s; FILE *f; int n; int pending; } src;
static int sget(src *r) {
  int c;
  if (r->pending >= 0) { c = r->pending; r->pending = -1; r->n++; return c; }
  if (r->f) c = fgetc(r->f);
  else if (*r->s) c = (unsigned char)*r->s++;
  else c = -1;
  if (c >= 0) r->n++;
  return c;
}
static void sunget(src *r, int c) {
  if (c < 0) return;
  r->n--;
  if (r->f) ungetc(c, r->f); else r->s--;
}

static int vscan(src *r, const char *f, va_list ap) {
  int done = 0;
  r->pending = -1;
  for (; *f; f++) {
    int c, supp = 0, width = 0, lm = 0;
    if (isspace((unsigned char)*f)) { do c = sget(r); while (c >= 0 && isspace(c)); sunget(r, c); continue; }
    if (*f != '%') { c = sget(r); if (c != (unsigned char)*f) { sunget(r, c); return done ? done : (c < 0 ? -1 : 0); } continue; }
    f++;
    if (*f == '*') { supp = 1; f++; }
    while (isdigit((unsigned char)*f)) width = width * 10 + (*f++ - '0');
    for (;; f++) {
      if (*f == 'l') lm = lm == 1 ? 2 : 1; else if (*f == 'h') lm = lm == -1 ? -2 : -1;
      else if (*f == 'z' || *f == 'j' || *f == 't') lm = 2; else if (*f == 'L') lm = 3; else break;
    }
    if (!width) width = 1 << 30;
    if (*f == '%') { c = sget(r); if (c != '%') { sunget(r, c); return done; } continue; }
    if (*f == 'n') { if (!supp) *va_arg(ap, int *) = r->n; continue; }
    if (*f != 'c' && *f != '[') { do c = sget(r); while (c >= 0 && isspace(c)); sunget(r, c); }
    switch (*f) {
      case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': {
        char buf[80]; int n = 0, base = *f == 'o' ? 8 : (*f == 'x' || *f == 'X') ? 16 : *f == 'i' ? 0 : 10;
        unsigned long long v;
        c = sget(r);
        if (c == '-' || c == '+') { buf[n++] = (char)c; width--; c = sget(r); }
        while (c >= 0 && n < 78 && width > 0 && (isxdigit(c) || (c == 'x' || c == 'X') ) && (base == 16 || base == 0 ? 1 : isdigit(c))) { buf[n++] = (char)c; width--; c = sget(r); }
        sunget(r, c);
        buf[n] = 0;
        if (n == 0 || (n == 1 && (buf[0] == '-' || buf[0] == '+'))) return done ? done : (c < 0 ? -1 : 0);
        if (*f == 'd' || *f == 'i') v = (unsigned long long)strtoll(buf, 0, base); else v = strtoull(buf, 0, base);
        if (!supp) {
          if (lm >= 2) *va_arg(ap, unsigned long long *) = v;
          else if (lm == 1) *va_arg(ap, unsigned long *) = (unsigned long)v;
          else if (lm == -1) *va_arg(ap, unsigned short *) = (unsigned short)v;
          else if (lm == -2) *va_arg(ap, unsigned char *) = (unsigned char)v;
          else *va_arg(ap, unsigned *) = (unsigned)v;
          done++;
        }
        break;
      }
      case 'f': case 'e': case 'g': case 'E': case 'G': case 'a': {
        char buf[400]; int n = 0; char *end; double v;
        c = sget(r);
        while (c >= 0 && n < 398 && width > 0 && (isalnum(c) || c == '.' || c == '-' || c == '+')) {
          if ((c == '-' || c == '+') && n && !(buf[n - 1] == 'e' || buf[n - 1] == 'E' || buf[n - 1] == 'p' || buf[n - 1] == 'P')) break;
          buf[n++] = (char)c; width--; c = sget(r);
        }
        sunget(r, c);
        buf[n] = 0;
        v = strtod(buf, &end);
        if (end == buf) return done ? done : (c < 0 ? -1 : 0);
        { int back = n - (int)(end - buf); while (back-- > 0) { sunget(r, (unsigned char)buf[--n]); } }
        if (!supp) { if (lm == 3) *va_arg(ap, long double *) = v; else if (lm == 1) *va_arg(ap, double *) = v; else *va_arg(ap, float *) = (float)v; done++; }
        break;
      }
      case 's': {
        char *d = supp ? 0 : va_arg(ap, char *);
        int n = 0;
        c = sget(r);
        if (c < 0) return done ? done : -1;
        while (c >= 0 && !isspace(c) && n < width) { if (d) d[n] = (char)c; n++; c = sget(r); }
        sunget(r, c);
        if (d) { d[n] = 0; done++; }
        break;
      }
      case 'c': {
        char *d = supp ? 0 : va_arg(ap, char *);
        int n = *(f - 1) >= '0' && *(f - 1) <= '9' ? width : 1, i;
        for (i = 0; i < n; i++) { c = sget(r); if (c < 0) return done ? done : -1; if (d) d[i] = (char)c; }
        if (d) done++;
        break;
      }
      case '[': {
        char set[256]; int neg = 0, n = 0, i; char *d = supp ? 0 : va_arg(ap, char *);
        memset(set, 0, sizeof set);
        f++;
        if (*f == '^') { neg = 1; f++; }
        if (*f == ']') { set[']'] = 1; f++; }
        while (*f && *f != ']') {
          if (f[1] == '-' && f[2] && f[2] != ']') { for (i = (unsigned char)f[0]; i <= (unsigned char)f[2]; i++) set[i] = 1; f += 3; }
          else set[(unsigned char)*f++] = 1;
        }
        c = sget(r);
        if (c < 0) return done ? done : -1;
        while (c >= 0 && (set[c] != neg) && n < width) { if (d) d[n] = (char)c; n++; c = sget(r); }
        sunget(r, c);
        if (!n) return done;
        if (d) { d[n] = 0; done++; }
        break;
      }
      case 'p': {
        char buf[40]; int n = 0; void *v;
        c = sget(r);
        while (c >= 0 && n < 38 && (isxdigit(c) || c == 'x' || c == 'X')) { buf[n++] = (char)c; c = sget(r); }
        sunget(r, c); buf[n] = 0;
        if (!n) return done;
        v = (void *)strtoull(buf, 0, 16);
        if (!supp) { *va_arg(ap, void **) = v; done++; }
        break;
      }
      default: return done;
    }
  }
  return done;
}
int vsscanf(const char *s, const char *f, va_list ap) { src r; r.s = s; r.f = 0; r.n = 0; return vscan(&r, f, ap); }
int vfscanf(FILE *fp, const char *f, va_list ap) { src r; r.s = 0; r.f = fp; r.n = 0; return vscan(&r, f, ap); }
int vscanf(const char *f, va_list ap) { return vfscanf(stdin, f, ap); }
int sscanf(const char *s, const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vsscanf(s, f, ap); va_end(ap); return r; }
int fscanf(FILE *fp, const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vfscanf(fp, f, ap); va_end(ap); return r; }
int scanf(const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vfscanf(stdin, f, ap); va_end(ap); return r; }
