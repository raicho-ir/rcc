/* differential test of src/x86asm.c against the system assembler: each line of the input file is assembled both ways */
#include "../src/x86asm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int run(const char *cmd) { return system(cmd); }
static int sys_assemble(const char *line, uint8_t *out) {
  FILE *f = fopen("/tmp/ac.s", "w"); uint8_t buf[4096]; FILE *o; int n;
  fprintf(f, ".text\n%s\n", line); fclose(f);
  if (run("cc -c -x assembler /tmp/ac.s -o /tmp/ac.o 2>/dev/null") || run("objcopy -O binary -j .text /tmp/ac.o /tmp/ac.bin 2>/dev/null")) return -1;
  o = fopen("/tmp/ac.bin", "rb"); n = (int)fread(buf, 1, sizeof buf, o); fclose(o); memcpy(out, buf, (size_t)n); return n;
}
int main(int argc, char **argv) {
  FILE *f = fopen(argv[1], "r"); char line[512]; int bad = 0, n = 0;
  while (fgets(line, sizeof line, f)) {
    uint8_t *mine; int ml, sl; uint8_t ref[4096]; char err[256];
    line[strcspn(line, "\n")] = 0;
    if (!line[0] || line[0] == '#') continue;
    n++;
    sl = sys_assemble(line, ref);
    if (!x86_assemble(line, &mine, &ml, err, sizeof err)) { if (sl >= 0) { printf("FAIL (ours rejects: %s): %s\n", err, line); bad++; } continue; }
    if (sl < 0) { printf("FAIL (system rejects): %s\n", line); bad++; continue; }
    if (ml != sl || memcmp(mine, ref, (size_t)ml)) {
      int i; printf("FAIL %s\n  ours:", line); for (i = 0; i < ml; i++) printf(" %02x", mine[i]);
      printf("\n  ref: "); for (i = 0; i < sl; i++) printf(" %02x", ref[i]); printf("\n"); bad++;
    }
  }
  printf("asmcheck: %d lines, %d failures\n", n, bad);
  return bad != 0;
}
