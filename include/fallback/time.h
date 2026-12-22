#ifndef _RCC_TIME_H
#define _RCC_TIME_H
#include <stddef.h>
#ifdef _WIN32
typedef long long time_t;
typedef long clock_t;
#else
typedef long time_t;
typedef long clock_t;
#endif
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; long tm_gmtoff; const char *tm_zone; };
struct timespec { long tv_sec, tv_nsec; };
#define CLOCKS_PER_SEC 1000000
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
int clock_gettime(int, struct timespec *); int nanosleep(const struct timespec *, struct timespec *);
time_t time(time_t *); clock_t clock(void); double difftime(time_t, time_t);
struct tm *localtime(const time_t *); struct tm *gmtime(const time_t *); time_t mktime(struct tm *);
size_t strftime(char *, size_t, const char *, const struct tm *); char *ctime(const time_t *); char *asctime(const struct tm *);
struct tm *gmtime_r(const time_t *, struct tm *); struct tm *localtime_r(const time_t *, struct tm *);
#endif
