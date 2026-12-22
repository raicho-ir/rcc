#ifndef _RCC_NETINET_IN_H
#define _RCC_NETINET_IN_H
#include <sys/socket.h>
struct in_addr { unsigned s_addr; };
struct sockaddr_in { sa_family_t sin_family; unsigned short sin_port; struct in_addr sin_addr; unsigned char sin_zero[8]; };
#define INADDR_ANY ((unsigned)0)
#define INADDR_LOOPBACK ((unsigned)0x7f000001)
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
unsigned short htons(unsigned short); unsigned short ntohs(unsigned short); unsigned htonl(unsigned); unsigned ntohl(unsigned);
#endif
