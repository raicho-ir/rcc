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
