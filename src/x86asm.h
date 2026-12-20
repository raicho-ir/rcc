#ifndef X86ASM_H
#define X86ASM_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* assemble AT&T-syntax x86_64 text into position-independent machine code */
/* whole-file assembly into sections, symbols and relocations (kinds/numbers follow raicho.h's object API) */
typedef struct { char *name; int kind; unsigned flags, align; uint8_t *data; size_t len; uint64_t bss; } XSec;
typedef struct { char *name; int sec; uint64_t value, size; int bind, type, vis; } XSym;
typedef struct { int sec; uint64_t off; int kind; int sym; int64_t addend; } XRel;
typedef struct { XSec *secs; int nsecs; XSym *syms; int nsyms; XRel *rels; int nrels; } XObj;
bool x86_assemble_obj(const char *text, XObj *out, char *err, size_t errn);
bool x86_assemble(const char *text, uint8_t **out, int *len, char *err, size_t errn);
#endif
