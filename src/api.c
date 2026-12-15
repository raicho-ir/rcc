#include "../api/rcc.h"
#include <stdlib.h>
#include <string.h>
int rcc_compile(const char *input, const char *output, const char *const *opts, int nopts) {
  char **av = malloc(sizeof(char *) * (size_t)(nopts + 5));
  int n = 0, i, rc;
  if (!av) return 1;
  av[n++] = (char *)"rcc";
  for (i = 0; i < nopts; i++) av[n++] = (char *)opts[i];
  av[n++] = (char *)input;
  if (output) { av[n++] = (char *)"-o"; av[n++] = (char *)output; }
  av[n] = NULL;
  rc = rcc_main(n, av);
  free(av);
  return rc;
}
