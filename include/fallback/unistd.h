#ifndef _RCC_UNISTD_H
#define _RCC_UNISTD_H
#include <stddef.h>
typedef long ssize_t;
typedef long off_t;
typedef int pid_t;
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
ssize_t read(int, void *, size_t); ssize_t write(int, const void *, size_t); int close(int);
int getpid(void); int getppid(void); unsigned sleep(unsigned); int usleep(unsigned);
long lseek(int, long, int); int unlink(const char *); int rmdir(const char *); int chdir(const char *);
char *getcwd(char *, size_t); int access(const char *, int); int dup(int); int dup2(int, int); int pipe(int *);
int isatty(int); int fork(void); int execve(const char *, char *const *, char *const *);
void _exit(int) __attribute__((noreturn));
extern char **environ;
int getuid(void); int geteuid(void); int getgid(void); int getegid(void); int execv(const char *, char *const *); int execvp(const char *, char *const *);
int gethostname(char *, size_t); long sysconf(int); unsigned alarm(unsigned); int waitpid(int, int *, int); int ioctl(int, unsigned long, ...);
int getopt(int, char *const *, const char *);
extern char *optarg; extern int optind, opterr, optopt;
#define _SC_CLK_TCK 2
#define _SC_OPEN_MAX 4
#define _SC_PAGESIZE 30
#define _SC_PAGE_SIZE 30
#define _SC_NPROCESSORS_CONF 83
#define _SC_NPROCESSORS_ONLN 84
#endif
