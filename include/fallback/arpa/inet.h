#ifndef _RCC_ARPA_INET_H
#define _RCC_ARPA_INET_H
#include <netinet/in.h>
unsigned inet_addr(const char *); char *inet_ntoa(struct in_addr); int inet_pton(int, const char *, void *); const char *inet_ntop(int, const void *, char *, socklen_t);
#endif
