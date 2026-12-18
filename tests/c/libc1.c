#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <errno.h>
#include <limits.h>
#include <float.h>
#include <stdint.h>
#include <inttypes.h>
#include <assert.h>
#include <setjmp.h>
#include <signal.h>
#include <locale.h>
#include <wchar.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <regex.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdarg.h>
#include <stdbool.h>

static jmp_buf jb;
static volatile sig_atomic_t got;
static void onsig(int s){ got = s; }
static int cmp(const void *a, const void *b){ return *(const int*)a - *(const int*)b; }
static void *thr(void *p){ *(int*)p += 5; return p; }
static int vsum(int n, ...){ va_list ap; int s=0; va_start(ap,n); while(n--) s+=va_arg(ap,int); va_end(ap); return s; }

int main(void){
  char buf[128]; int a[] = {5,3,9,1,7};
  qsort(a, 5, sizeof a[0], cmp);
  printf("%d %d %d\n", a[0], a[2], a[4]);
  snprintf(buf, sizeof buf, "%s-%05d-%.3f-%x-%" PRId64, "x", 42, 3.14159, 255, (int64_t)-7);
  puts(buf);
  printf("%.4f %.4f %.4f %g\n", sin(1.0), sqrt(2.0), pow(2.0, 0.5), fmod(10.0, 3.0));
  printf("%d %d %ld %lu\n", INT_MAX, (int)sizeof(long double), LONG_MIN, (unsigned long)SIZE_MAX);
  printf("%s %d %d\n", strerror(ENOENT), isalpha('a'), toupper('z'));
  if (setjmp(jb) == 0) longjmp(jb, 3); else puts("longjmp ok");
  signal(SIGUSR1, onsig); raise(SIGUSR1); printf("sig %d\n", (int)got);
  setlocale(LC_ALL, "C");
  wchar_t w[8]; swprintf(w, 8, L"%d", 123); printf("%d\n", (int)wcslen(w));
  regex_t re; regcomp(&re, "a+b", REG_EXTENDED); printf("re %d\n", regexec(&re, "xaab", 0, NULL, 0)); regfree(&re);
  pthread_t t; int v = 1; pthread_create(&t, NULL, thr, &v); pthread_join(t, NULL); printf("thr %d\n", v);
  struct stat st; printf("stat %d\n", stat("/", &st) == 0 && S_ISDIR(st.st_mode));
  DIR *d = opendir("/"); printf("dir %d\n", d != NULL); if (d) closedir(d);
  struct in_addr ia; inet_pton(AF_INET, "1.2.3.4", &ia); printf("%s %u\n", inet_ntoa(ia), (unsigned)ntohl(ia.s_addr));
  time_t tt = 86400*365; struct tm *tm = gmtime(&tt); strftime(buf, sizeof buf, "%Y-%m-%d", tm); puts(buf);
  printf("%d\n", vsum(4, 1,2,3,4));
  char *p = strdup("hello"); p[0] = 'H'; printf("%s %zu\n", p, strlen(p)); free(p);
  printf("%f %f %d\n", DBL_EPSILON, FLT_MAX, DBL_DIG);
  assert(1+1==2);
  printf("%lld %llu\n", (long long)LLONG_MIN, (unsigned long long)ULLONG_MAX);
  return 0;
}
