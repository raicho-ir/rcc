/* mkar: write a Unix ar archive (GNU/SysV long-name table) without needing the system ar */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
  FILE *o;
  int i;
  char *names = NULL; size_t nlen = 0;
  if (argc < 3) { fprintf(stderr, "usage: mkar out.a members...\n"); return 2; }
  o = fopen(argv[1], "wb");
  if (!o) return 1;
  fputs("!<arch>\n", o);
  for (i = 2; i < argc; i++) {
    const char *base = strrchr(argv[i], '/');
    base = base ? base + 1 : argv[i];
    if (strlen(base) > 15) { names = realloc(names, nlen + strlen(base) + 3); sprintf(names + nlen, "%s/\n", base); nlen += strlen(base) + 2; }
  }
  if (nlen) { fprintf(o, "%-16s%-12s%-6s%-6s%-8s%-10zu`\n", "//", "0", "0", "0", "0", nlen); fwrite(names, 1, nlen, o); if (nlen & 1) fputc('\n', o); }
  nlen = 0;
  for (i = 2; i < argc; i++) {
    FILE *f = fopen(argv[i], "rb");
    long n; char *b; char nm[32];
    const char *base = strrchr(argv[i], '/');
    base = base ? base + 1 : argv[i];
    if (!f) { fprintf(stderr, "mkar: cannot open %s\n", argv[i]); return 1; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    if (strlen(base) > 15) { snprintf(nm, sizeof nm, "/%zu", nlen); nlen += strlen(base) + 2; }
    else snprintf(nm, sizeof nm, "%s/", base);
    fprintf(o, "%-16s%-12s%-6s%-6s%-8s%-10ld`\n", nm, "0", "0", "0", "644", n);
    fwrite(b, 1, (size_t)n, o);
    if (n & 1) fputc('\n', o);
    free(b);
  }
  fclose(o);
  return 0;
}
