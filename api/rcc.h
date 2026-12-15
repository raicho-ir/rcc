/* rcc.h - embedding API of librcc (static library). The compiler keeps process-global state: not re-entrant. */
#ifndef RCC_API_H
#define RCC_API_H
#ifdef __cplusplus
extern "C" {
#endif
/* same as the command line driver: rcc_main(argc, argv) behaves like `rcc args...`; returns the exit status */
int rcc_main(int argc, char **argv);
/* compile one C file: rcc_compile("in.c", "out.o" or "out.exe", opts, nopts) with options such as "-O2", "-c", "-Iinc" */
int rcc_compile(const char *input, const char *output, const char *const *opts, int nopts);
#ifdef __cplusplus
}
#endif
#endif
