#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
int main(void) { char b[256]; int fd = open("rcc_u_t.txt", O_WRONLY|O_CREAT|O_TRUNC, 0644); write(fd, "hi\n", 3); close(fd);
 fd = open("rcc_u_t.txt", O_RDONLY); int n = read(fd, b, 10); close(fd); printf("%d\n", n); printf("%d\n", getcwd(b, 256) != 0); printf("%d\n", access("rcc_u_t.txt", 0)); unlink("rcc_u_t.txt"); printf("%d\n", getpid() > 0); return 0; }
