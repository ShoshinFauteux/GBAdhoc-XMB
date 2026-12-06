/* fp_rename.h -- TESTS ONLY: force-included (after wincompat.h) into GBAdhoc's unmodified relay
 * test client (shared/relay/tests/relay_client.c) so its socket calls go over the simulated
 * PSP's USB cable (fakepsp.c), the way psp/online/ol_net.h turns the online PRX's sceNetInet
 * calls into GBAdhoc Link records on a real PSP.  Winsock's own declarations were read before
 * these names change (wincompat.h includes winsock2.h first). */
#ifndef FP_RENAME_H
#define FP_RENAME_H
#include <stddef.h>
struct sockaddr;
int fp_socket(int domain, int type, int proto);
int fp_bind(int fd, const struct sockaddr *a, int al);
int fp_sendto(int fd, const void *buf, size_t n, int fl, const struct sockaddr *a, int al);
int fp_recvfrom(int fd, void *buf, size_t cap, int fl, struct sockaddr *a, int *al);
int fp_setsockopt(int fd, int level, int opt, const void *v, int vl);
int fp_getsockname(int fd, struct sockaddr *a, int *al);
int fp_connect(int fd, const struct sockaddr *a, int al);
int fp_close(int fd);
int fp_fcntl(int fd, int cmd, int fl);
int fp_usleep(unsigned us);
#undef close
#undef fcntl
#undef usleep
#define socket      fp_socket
#define bind        fp_bind
#define sendto      fp_sendto
#define recvfrom    fp_recvfrom
#define setsockopt  fp_setsockopt
#define getsockname fp_getsockname
#define connect     fp_connect
#define close(fd)   fp_close(fd)
#define fcntl(fd, cmd, fl) fp_fcntl(fd, cmd, fl)
#define usleep(us)  fp_usleep(us)
#endif
