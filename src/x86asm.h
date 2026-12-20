#ifndef X86ASM_H
#define X86ASM_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* assemble AT&T-syntax x86_64 text into position-independent machine code */
bool x86_assemble(const char *text, uint8_t **out, int *len, char *err, size_t errn);
#endif
