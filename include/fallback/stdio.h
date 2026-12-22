#ifndef _RCC_STDIO_H
#define _RCC_STDIO_H
#include <stddef.h>
#include <stdarg.h>
#ifdef _WIN32
struct _IO_FILE { char _pad[48]; };
#endif
typedef struct _IO_FILE FILE;
typedef long fpos_t;
#define EOF (-1)
#define BUFSIZ 8192
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
#define FILENAME_MAX 4096
#define FOPEN_MAX 16
#ifdef _WIN32
FILE *__iob_func(void);
#define stdin (__iob_func() + 0)
#define stdout (__iob_func() + 1)
#define stderr (__iob_func() + 2)
#elif defined(__APPLE__)
extern FILE *__stdinp, *__stdoutp, *__stderrp;
#define stdin __stdinp
#define stdout __stdoutp
#define stderr __stderrp
#else
extern FILE *stdin, *stdout, *stderr;
#endif
int printf(const char *, ...); int fprintf(FILE *, const char *, ...); int sprintf(char *, const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int vprintf(const char *, va_list); int vfprintf(FILE *, const char *, va_list); int vsprintf(char *, const char *, va_list);
int vsnprintf(char *, size_t, const char *, va_list);
int scanf(const char *, ...); int fscanf(FILE *, const char *, ...); int sscanf(const char *, const char *, ...);
int puts(const char *); int putchar(int); int fputs(const char *, FILE *); int fputc(int, FILE *); int putc(int, FILE *);
int getchar(void); int fgetc(FILE *); int getc(FILE *); char *fgets(char *, int, FILE *); int ungetc(int, FILE *);
FILE *fopen(const char *, const char *); int fclose(FILE *); int fflush(FILE *);
size_t fread(void *, size_t, size_t, FILE *); size_t fwrite(const void *, size_t, size_t, FILE *);
int fseek(FILE *, long, int); long ftell(FILE *); void rewind(FILE *); int feof(FILE *); int ferror(FILE *);
int remove(const char *); int rename(const char *, const char *); void perror(const char *);
FILE *tmpfile(void); void setbuf(FILE *, char *); int setvbuf(FILE *, char *, int, size_t); void clearerr(FILE *);
long getline(char **, size_t *, FILE *); long getdelim(char **, size_t *, int, FILE *); int dprintf(int, const char *, ...);
#endif
