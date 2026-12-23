/* formatted output, exact double conversion */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <math.h>
#include "internal.h"

typedef struct { void (*put)(void *, const char *, size_t); void *arg; size_t count; } sink;
static void out(sink *s, const char *p, size_t n) { if (n) { s->put(s->arg, p, n); s->count += n; } }
static void pad(sink *s, char c, int n) { char b[32]; memset(b, c, sizeof b); while (n > 0) { int k = n < 32 ? n : 32; out(s, b, (size_t)k); n -= k; } }

/* ---- exact decimal digits of a finite double: value = 0.d1d2...dn * 10^dexp ---- */
#define NLIMB 40
static int dbl_digits(double v, char *dig, int cap, int *dexp) {
  uint64_t bits, m;
  int e, i, nd = 0, fracdigits = 0;
  uint32_t limb[NLIMB * 2 + 8];
  int nl = 0;
  char tmp[NLIMB * 9 * 2 + 16];
  memcpy(&bits, &v, 8);
  e = (int)((bits >> 52) & 0x7ff);
  m = bits & 0xfffffffffffffull;
  if (e == 0) e = 1; else m |= 1ull << 52;
  e -= 1075;
  if (m == 0) { dig[0] = '0'; *dexp = 1; return 1; }
  while (m) { limb[nl++] = (uint32_t)(m % 1000000000u); m /= 1000000000u; }
  if (e > 0) { /* multiply by 2^e */
    while (e > 0) {
      int sh = e > 28 ? 28 : e;
      uint64_t carry = 0;
      for (i = 0; i < nl; i++) { uint64_t t = ((uint64_t)limb[i] << sh) + carry; limb[i] = (uint32_t)(t % 1000000000u); carry = t / 1000000000u; }
      while (carry) { limb[nl++] = (uint32_t)(carry % 1000000000u); carry /= 1000000000u; }
      e -= sh;
    }
  } else if (e < 0) { /* multiply by 5^-e, the value is then n / 10^-e */
    int k = -e;
    fracdigits = k;
    while (k > 0) {
      int st = k >= 13 ? 13 : k;
      uint64_t mul = 1;
      uint64_t carry = 0;
      int z;
      for (z = 0; z < st; z++) mul *= 5;
      for (i = 0; i < nl; i++) { uint64_t t = (uint64_t)limb[i] * mul + carry; limb[i] = (uint32_t)(t % 1000000000u); carry = t / 1000000000u; }
      while (carry) { limb[nl++] = (uint32_t)(carry % 1000000000u); carry /= 1000000000u; }
      k -= st;
    }
  }
  /* limbs to text */
  { int p = 0, L;
    for (i = nl - 1; i >= 0; i--) {
      char b[10]; int j;
      for (j = 8; j >= 0; j--) { b[j] = (char)('0' + limb[i] % 10); limb[i] /= 10; }
      if (i == nl - 1) { j = 0; while (j < 8 && b[j] == '0') j++; memcpy(tmp + p, b + j, (size_t)(9 - j)); p += 9 - j; }
      else { memcpy(tmp + p, b, 9); p += 9; }
    }
    L = p;
    *dexp = L - fracdigits;
    while (L > 1 && tmp[L - 1] == '0') L--;
    nd = L < cap ? L : cap;
    memcpy(dig, tmp, (size_t)nd);
  }
  return nd;
}

/* round digit string to `keep` digits (round half even on exact digits); returns new count, may bump *dexp */
static int round_digits(char *dig, int nd, int keep, int *dexp) {
  int up = 0, i;
  if (keep >= nd) return nd;
  if (keep < 0) return 0;
  if (dig[keep] > '5') up = 1;
  else if (dig[keep] == '5') {
    int rest = 0;
    for (i = keep + 1; i < nd; i++) if (dig[i] != '0') { rest = 1; break; }
    if (rest) up = 1; else up = keep > 0 ? ((dig[keep - 1] - '0') & 1) : 0;
  }
  nd = keep;
  if (up) {
    for (i = keep - 1; i >= 0; i--) { if (dig[i] == '9') dig[i] = '0'; else { dig[i]++; break; } }
    if (i < 0) { memmove(dig + 1, dig, (size_t)keep); dig[0] = '1'; (*dexp)++; if (keep == 0) nd = 1; else nd = keep; }
  }
  return nd;
}

#define FL_MINUS 1
#define FL_PLUS 2
#define FL_SPACE 4
#define FL_ALT 8
#define FL_ZERO 16

static void fmt_float(sink *s, double v, char conv, int prec, int fl, int width) {
  char dig[1200], buf[1500];
  int nd, dexp, neg = 0, n = 0, i, upper = conv >= 'A' && conv <= 'Z';
  char lc = (char)(upper ? conv + 32 : conv);
  const char *special = 0;
  uint64_t bits;
  memcpy(&bits, &v, 8);
  if (bits >> 63) { neg = 1; v = -v; }
  if (v != v) special = upper ? "NAN" : "nan";
  else if (v == __builtin_huge_val()) special = upper ? "INF" : "inf";
  if (special) {
    int len = 3 + (neg || (fl & (FL_PLUS | FL_SPACE)) ? 1 : 0);
    if (!(fl & FL_MINUS)) pad(s, ' ', width - len);
    if (neg) out(s, "-", 1); else if (fl & FL_PLUS) out(s, "+", 1); else if (fl & FL_SPACE) out(s, " ", 1);
    out(s, special, 3);
    if (fl & FL_MINUS) pad(s, ' ', width - len);
    return;
  }
  if (prec < 0) prec = 6;
  nd = dbl_digits(v, dig, (int)sizeof dig - 8, &dexp);
  if (v == 0) { dexp = 1; }
  if (lc == 'g') {
    int P = prec ? prec : 1, X;
    if (v == 0) X = 0;
    else { int d2 = dexp; int k = round_digits(dig, nd, P, &d2); (void)k; X = d2 - 1; }
    if (P > X && X >= -4) { conv = 'f'; prec = P - 1 - X; } else { conv = (char)(upper ? 'E' : 'e'); prec = P - 1; }
    lc = (char)(conv | 32);
    if (!(fl & FL_ALT)) fl |= 0x100; /* strip trailing zeros */
    if (v != 0) nd = dbl_digits(v, dig, (int)sizeof dig - 8, &dexp);
  }
  if (lc == 'f') {
    int keep = dexp + prec, intd;
    if (v == 0) { nd = 1; dig[0] = '0'; dexp = 1; keep = 1 + prec; }
    nd = round_digits(dig, nd, keep, &dexp);
    if (keep < 0 || nd == 0) { nd = 0; }
    /* integer part */
    if (dexp <= 0 || nd == 0) buf[n++] = '0';
    else for (i = 0; i < dexp; i++) buf[n++] = i < nd ? dig[i] : '0';
    intd = n;
    if (prec > 0 || (fl & FL_ALT)) {
      buf[n++] = '.';
      for (i = 0; i < prec; i++) {
        int idx = dexp + i;
        buf[n++] = (idx >= 0 && idx < nd && nd > 0) ? dig[idx] : '0';
      }
      if (fl & 0x100) { while (n > intd + 1 && buf[n - 1] == '0') n--; if (buf[n - 1] == '.' && !(fl & FL_ALT)) n--; }
    }
  } else { /* e */
    int ex;
    if (v == 0) { nd = 1; dig[0] = '0'; dexp = 1; }
    nd = round_digits(dig, nd, prec + 1, &dexp);
    ex = v == 0 ? 0 : dexp - 1;
    buf[n++] = nd > 0 ? dig[0] : '0';
    if (prec > 0 || (fl & FL_ALT)) {
      buf[n++] = '.';
      for (i = 1; i <= prec; i++) buf[n++] = i < nd ? dig[i] : '0';
      if (fl & 0x100) { while (buf[n - 1] == '0') n--; if (buf[n - 1] == '.' && !(fl & FL_ALT)) n--; }
    }
    buf[n++] = upper ? 'E' : 'e';
    buf[n++] = ex < 0 ? '-' : '+';
    if (ex < 0) ex = -ex;
    if (ex >= 100) buf[n++] = (char)('0' + ex / 100);
    buf[n++] = (char)('0' + ex / 10 % 10);
    buf[n++] = (char)('0' + ex % 10);
  }
  {
    char sg = neg ? '-' : (fl & FL_PLUS) ? '+' : (fl & FL_SPACE) ? ' ' : 0;
    int total = n + (sg ? 1 : 0);
    if (!(fl & (FL_MINUS | FL_ZERO))) pad(s, ' ', width - total);
    if (sg) out(s, &sg, 1);
    if ((fl & FL_ZERO) && !(fl & FL_MINUS)) pad(s, '0', width - total);
    out(s, buf, (size_t)n);
    if (fl & FL_MINUS) pad(s, ' ', width - total);
  }
}

static int do_printf(sink *s, const char *f, va_list ap) {
  for (; *f; f++) {
    int fl = 0, width = 0, prec = -1, lenmod = 0, isld = 0;
    char c;
    if (*f != '%') { const char *p = f; while (f[1] && f[1] != '%') f++; out(s, p, (size_t)(f - p + 1)); continue; }
    f++;
    for (;; f++) {
      if (*f == '-') fl |= FL_MINUS; else if (*f == '+') fl |= FL_PLUS; else if (*f == ' ') fl |= FL_SPACE;
      else if (*f == '#') fl |= FL_ALT; else if (*f == '0') fl |= FL_ZERO; else break;
    }
    if (*f == '*') { width = va_arg(ap, int); if (width < 0) { fl |= FL_MINUS; width = -width; } f++; }
    else while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
    if (*f == '.') {
      f++; prec = 0;
      if (*f == '*') { prec = va_arg(ap, int); f++; }
      else while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0');
    }
    for (;; f++) {
      if (*f == 'l') lenmod = lenmod == 1 ? 2 : 1;
      else if (*f == 'h') lenmod = lenmod == -1 ? -2 : -1;
      else if (*f == 'z' || *f == 't' || *f == 'j') lenmod = 2;
      else if (*f == 'L') { lenmod = 2; isld = 1; }
      else if (*f == 'q') lenmod = 2;
      else break;
    }
    c = *f;
    if (!c) break;
    switch (c) {
      case '%': out(s, "%", 1); break;
      case 'c': {
        char ch = (char)va_arg(ap, int);
        if (!(fl & FL_MINUS)) pad(s, ' ', width - 1);
        out(s, &ch, 1);
        if (fl & FL_MINUS) pad(s, ' ', width - 1);
        break;
      }
      case 's': {
        const char *str = va_arg(ap, const char *);
        size_t l;
        if (!str) str = "(null)";
        l = prec >= 0 ? strnlen(str, (size_t)prec) : strlen(str);
        if (!(fl & FL_MINUS)) pad(s, ' ', width - (int)l);
        out(s, str, l);
        if (fl & FL_MINUS) pad(s, ' ', width - (int)l);
        break;
      }
      case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': case 'b': {
        char buf[72], *e = buf + sizeof buf, *q = e;
        unsigned long long v;
        int neg = 0, base = c == 'o' ? 8 : (c == 'x' || c == 'X' || c == 'p') ? 16 : c == 'b' ? 2 : 10, nd, total, zeros;
        const char *prefix = "";
        const char *digs = c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        if (c == 'd' || c == 'i') {
          long long sv = lenmod >= 1 ? (lenmod == 1 ? va_arg(ap, long) : va_arg(ap, long long)) : (lenmod == -1 ? (short)va_arg(ap, int) : lenmod == -2 ? (signed char)va_arg(ap, int) : va_arg(ap, int));
          if (sv < 0) { neg = 1; v = 0ull - (unsigned long long)sv; } else v = (unsigned long long)sv;
        } else if (c == 'p') { v = (unsigned long long)(uintptr_t)va_arg(ap, void *); prefix = "0x"; if (!v) { prefix = ""; } }
        else {
          v = lenmod >= 1 ? (lenmod == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned long long)) : (lenmod == -1 ? (unsigned short)va_arg(ap, unsigned) : lenmod == -2 ? (unsigned char)va_arg(ap, unsigned) : va_arg(ap, unsigned));
          if ((fl & FL_ALT) && v) prefix = c == 'x' ? "0x" : c == 'X' ? "0X" : c == 'b' ? "0b" : "";
        }
        if (c == 'p' && !v) { const char *nil = "(nil)"; if (!(fl & FL_MINUS)) pad(s, ' ', width - 5); out(s, nil, 5); if (fl & FL_MINUS) pad(s, ' ', width - 5); break; }
        if (v == 0 && prec == 0) { /* no digits */ }
        else do { *--q = digs[v % (unsigned)base]; v /= (unsigned)base; } while (v);
        nd = (int)(e - q);
        if (c == 'o' && (fl & FL_ALT) && (nd == 0 || *q != '0')) { *--q = '0'; nd++; }
        zeros = prec > nd ? prec - nd : 0;
        total = nd + zeros + (int)strlen(prefix) + ((neg || (fl & (FL_PLUS | FL_SPACE))) && (c == 'd' || c == 'i') ? 1 : 0);
        if (prec < 0 && (fl & FL_ZERO) && !(fl & FL_MINUS) && width > total) zeros += width - total, total = width;
        if (!(fl & FL_MINUS)) pad(s, ' ', width - total);
        if (c == 'd' || c == 'i') { if (neg) out(s, "-", 1); else if (fl & FL_PLUS) out(s, "+", 1); else if (fl & FL_SPACE) out(s, " ", 1); }
        out(s, prefix, strlen(prefix));
        pad(s, '0', zeros);
        out(s, q, (size_t)nd);
        if (fl & FL_MINUS) pad(s, ' ', width - total);
        break;
      }
      case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
        fmt_float(s, isld ? (double)va_arg(ap, long double) : va_arg(ap, double), c, prec, fl, width);
        break;
      case 'a': case 'A': { /* hexadecimal float */
        double v = isld ? (double)va_arg(ap, long double) : va_arg(ap, double);
        uint64_t b; char buf[40]; int n = 0, ex, i; uint64_t m;
        memcpy(&b, &v, 8);
        if (b >> 63) buf[n++] = '-';
        ex = (int)((b >> 52) & 0x7ff); m = b & 0xfffffffffffffull;
        n += snprintf(buf + n, 30, "0x%d", ex ? 1 : 0);
        if (m) { buf[n++] = '.'; for (i = 48; i >= 0; i -= 4) { int d = (int)((m >> i) & 15); if (!(m & (((uint64_t)1 << i) - 1)) && !d) { if (!(m & ((1ull << (i + 4)) - 1))) break; } buf[n++] = "0123456789abcdef"[d]; } while (buf[n - 1] == '0') n--; }
        n += snprintf(buf + n, 8, "p%+d", ex ? ex - 1023 : -1022);
        out(s, buf, (size_t)n);
        break;
      }
      case 'n': { int *p = va_arg(ap, int *); *p = (int)s->count; break; }
      default: out(s, f - 1, 2); break;
    }
  }
  return (int)s->count;
}

static void put_file(void *a, const char *p, size_t n) { fwrite(p, 1, n, (FILE *)a); }
typedef struct { char *buf; size_t cap, len; } sbuf;
static void put_buf(void *a, const char *p, size_t n) {
  sbuf *b = a;
  if (b->len < b->cap) { size_t c = b->cap - b->len < n ? b->cap - b->len : n; memcpy(b->buf + b->len, p, c); }
  b->len += n;
}

int vfprintf(FILE *f, const char *fmt, va_list ap) { sink s; s.put = put_file; s.arg = f; s.count = 0; return do_printf(&s, fmt, ap); }
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap) {
  sink s; sbuf b; int r;
  b.buf = buf; b.cap = n ? n - 1 : 0; b.len = 0;
  s.put = put_buf; s.arg = &b; s.count = 0;
  r = do_printf(&s, fmt, ap);
  if (n) buf[b.len < b.cap ? b.len : b.cap] = 0;
  return r;
}
int vsprintf(char *buf, const char *fmt, va_list ap) { return vsnprintf(buf, (size_t)-1 >> 1, fmt, ap); }
int printf(const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vfprintf(stdout, fmt, ap); va_end(ap); return r; }
int fprintf(FILE *f, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vfprintf(f, fmt, ap); va_end(ap); return r; }
int sprintf(char *b, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vsnprintf(b, (size_t)-1 >> 1, fmt, ap); va_end(ap); return r; }
int snprintf(char *b, size_t n, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vsnprintf(b, n, fmt, ap); va_end(ap); return r; }
int vasprintf(char **out_, const char *fmt, va_list ap) {
  va_list c; int n;
  va_copy(c, ap);
  n = vsnprintf(0, 0, fmt, c);
  va_end(c);
  *out_ = malloc((size_t)n + 1);
  if (!*out_) return -1;
  return vsnprintf(*out_, (size_t)n + 1, fmt, ap);
}
int asprintf(char **o, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vasprintf(o, fmt, ap); va_end(ap); return r; }
