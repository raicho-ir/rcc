#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static const char *const wd[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

static struct tm *conv(const time_t *tp, struct tm *r) {
  long long t = *tp, days = t / 86400, rem = t % 86400;
  long long z, era, doe, yoe, y, doy, mp;
  if (rem < 0) { rem += 86400; days--; }
  r->tm_hour = (int)(rem / 3600); r->tm_min = (int)(rem % 3600 / 60); r->tm_sec = (int)(rem % 60);
  r->tm_wday = (int)((days + 4) % 7); if (r->tm_wday < 0) r->tm_wday += 7;
  z = days + 719468;
  era = (z >= 0 ? z : z - 146096) / 146097;
  doe = z - era * 146097;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = yoe + era * 400;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  r->tm_mday = (int)(doy - (153 * mp + 2) / 5 + 1);
  r->tm_mon = (int)(mp < 10 ? mp + 2 : mp - 10);
  if (r->tm_mon <= 1) y++;
  r->tm_year = (int)(y - 1900);
  { int leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    static const int cum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    r->tm_yday = cum[r->tm_mon] + r->tm_mday - 1 + (leap && r->tm_mon > 1); }
  r->tm_isdst = 0; r->tm_gmtoff = 0; r->tm_zone = "UTC";
  return r;
}
static struct tm tmbuf;
struct tm *gmtime(const time_t *t) { return conv(t, &tmbuf); }
struct tm *localtime(const time_t *t) { return conv(t, &tmbuf); } /* no time zone database: local time is UTC */
time_t mktime(struct tm *t) {
  long long y = t->tm_year + 1900LL, m = t->tm_mon, d;
  long long era, yoe, doy, doe;
  y += m / 12; m %= 12; if (m < 0) { m += 12; y--; }
  if (m <= 1) y--;
  era = (y >= 0 ? y : y - 399) / 400;
  yoe = y - era * 400;
  doy = (153 * (m > 1 ? m - 2 : m + 10) + 2) / 5 + t->tm_mday - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  d = era * 146097 + doe - 719468;
  { time_t r = (time_t)(d * 86400 + t->tm_hour * 3600LL + t->tm_min * 60LL + t->tm_sec); struct tm tmp; conv(&r, &tmp); *t = tmp; return r; }
}
char *asctime(const struct tm *t) {
  static char b[40];
  snprintf(b, sizeof b, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n", wd[t->tm_wday], mn[t->tm_mon], t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec, 1900 + t->tm_year);
  return b;
}
char *ctime(const time_t *t) { return asctime(localtime(t)); }

size_t strftime(char *s, size_t max, const char *f, const struct tm *t) {
  size_t n = 0;
  char tmp[64];
  for (; *f; f++) {
    const char *add = tmp;
    if (*f != '%') { if (n + 1 >= max) return 0; s[n++] = *f; continue; }
    f++;
    switch (*f) {
      case 'Y': snprintf(tmp, sizeof tmp, "%d", 1900 + t->tm_year); break;
      case 'y': snprintf(tmp, sizeof tmp, "%02d", t->tm_year % 100); break;
      case 'm': snprintf(tmp, sizeof tmp, "%02d", t->tm_mon + 1); break;
      case 'd': snprintf(tmp, sizeof tmp, "%02d", t->tm_mday); break;
      case 'e': snprintf(tmp, sizeof tmp, "%2d", t->tm_mday); break;
      case 'H': snprintf(tmp, sizeof tmp, "%02d", t->tm_hour); break;
      case 'I': snprintf(tmp, sizeof tmp, "%02d", t->tm_hour % 12 ? t->tm_hour % 12 : 12); break;
      case 'M': snprintf(tmp, sizeof tmp, "%02d", t->tm_min); break;
      case 'S': snprintf(tmp, sizeof tmp, "%02d", t->tm_sec); break;
      case 'p': add = t->tm_hour < 12 ? "AM" : "PM"; break;
      case 'j': snprintf(tmp, sizeof tmp, "%03d", t->tm_yday + 1); break;
      case 'a': snprintf(tmp, sizeof tmp, "%.3s", wd[t->tm_wday]); break;
      case 'A': add = wd[t->tm_wday]; break;
      case 'b': case 'h': snprintf(tmp, sizeof tmp, "%.3s", mn[t->tm_mon]); break;
      case 'B': add = mn[t->tm_mon]; break;
      case 'w': snprintf(tmp, sizeof tmp, "%d", t->tm_wday); break;
      case 'Z': add = t->tm_zone ? t->tm_zone : "UTC"; break;
      case 'z': add = "+0000"; break;
      case 'n': add = "\n"; break;
      case 't': add = "\t"; break;
      case '%': add = "%"; break;
      case 's': snprintf(tmp, sizeof tmp, "%ld", (long)mktime((struct tm *)t)); break;
      case 'F': snprintf(tmp, sizeof tmp, "%d-%02d-%02d", 1900 + t->tm_year, t->tm_mon + 1, t->tm_mday); break;
      case 'T': case 'X': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec); break;
      case 'R': snprintf(tmp, sizeof tmp, "%02d:%02d", t->tm_hour, t->tm_min); break;
      case 'D': case 'x': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", t->tm_mon + 1, t->tm_mday, t->tm_year % 100); break;
      case 'c': snprintf(tmp, sizeof tmp, "%.3s %.3s %2d %02d:%02d:%02d %d", wd[t->tm_wday], mn[t->tm_mon], t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec, 1900 + t->tm_year); break;
      default: tmp[0] = '%'; tmp[1] = *f; tmp[2] = 0; break;
    }
    { size_t l = strlen(add); if (n + l >= max) return 0; memcpy(s + n, add, l); n += l; }
  }
  if (n >= max) return 0;
  s[n] = 0;
  return n;
}
struct tm *gmtime_r(const time_t *t, struct tm *r) { return conv(t, r); }
struct tm *localtime_r(const time_t *t, struct tm *r) { return conv(t, r); }
