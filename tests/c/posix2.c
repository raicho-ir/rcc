#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <dirent.h>
#include <libgen.h>
#include <getopt.h>
#include <inttypes.h>
#include <time.h>
static int volatile got;
static void h(int s) { got = s; }
static int cmpr(const void *a, const void *b, void *c) { (void)c; return *(const int *)a - *(const int *)b; }
int main(int argc, char **argv) {
  char tmpl[] = "/tmp/rcc_posix2_XXXXXX"; char *line = 0; size_t cap = 0; FILE *f; int fd, a[5] = {5, 2, 9, 1, 7}, i, c;
  struct stat st; struct sigaction sa; char p1[] = "/usr/lib/x.c", p2[] = "/usr/lib/", p3[] = "x.c"; DIR *d; struct dirent *de; int found = 0;
  fd = mkstemp(tmpl); write(fd, "hello\nworld", 11); close(fd);
  f = fopen(tmpl, "r");
  printf("%ld ", (long)getline(&line, &cap, f)); printf("%s", line);
  printf("%ld %s\n", (long)getline(&line, &cap, f), line); fclose(f); free(line);
  stat(tmpl, &st); printf("size=%ld reg=%d\n", (long)st.st_size, S_ISREG(st.st_mode) != 0);
  d = opendir("/tmp"); while ((de = readdir(d))) if (!strcmp(de->d_name, tmpl + 5)) found = 1; closedir(d); printf("found=%d\n", found);
  unlink(tmpl);
  { char *m = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); strcpy(m, "mm"); printf("%s\n", m); munmap(m, 4096); }
  memset(&sa, 0, sizeof sa); sa.sa_handler = h; sigaction(SIGUSR1, &sa, 0); raise(SIGUSR1); printf("sig=%d\n", got);
  qsort_r(a, 5, sizeof a[0], cmpr, 0); for (i = 0; i < 5; i++) printf("%d ", a[i]); puts("");
  printf("%s|%s|%s|%s\n", basename(p1), dirname(p3), dirname(p2), basename(p3));
  printf("%d %d %d\n", ffs(8), ffs(0), ffsl(1L << 40));
  printf("%s %s\n", (char *)memmem("abcdef", 6, "cd", 2), strcasestr("Hello World", "WORLD"));
  printf("%.10f %.10f %.10f\n", erf(0.5), erfc(1.5), erf(3.0));
  printf("%.8f %.8f %.8f %.1f\n", lgamma(10.5), tgamma(0.5), tgamma(5.5), tgamma(6.0));
  printf("%g %g\n", exp2(10), exp2(-1.5));
  printf("%jd %jd\n", imaxabs(-5), strtoimax("-77", 0, 10));
  { char *av[] = {"prog", "-a", "-b", "val", "-cX", "rest", 0}; int n = 6; optind = 1;
    while ((c = getopt(n, av, "ab:c:")) != -1) printf("%c:%s ", c, optarg ? optarg : "-"); printf("ind=%d\n", optind); }
  { time_t t = 86400 * 365; struct tm r; gmtime_r(&t, &r); printf("%d %d %d\n", r.tm_year, r.tm_mon, r.tm_mday); }
  (void)argc; (void)argv;
  return 0;
}
