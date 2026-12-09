/* fakepsp.c -- TESTS ONLY: a PSP in USB (via PC) mode, simulated on this PC, for the app's
 * end-to-end test (test_usblink.sh).  It is the PSP's own side of GBAdhoc's USB connection
 * mode -- usbnet_core.c, the code the PSP's online module runs, with the kernel module's two
 * jobs (gl_batch_from_tx, gl_rx_store) -- and, on top of it, GBAdhoc's unmodified relay test
 * client (a real netdrv session over transport_relay).  Its "USB cable" is a loopback TCP
 * stream that GBAdhoc-XMB-fakeusb.exe opens in place of libusb (glh_usb_tcp.c).
 *
 *   fakepsp --cable PORT [--hold-ms N] [--plug-after-ms N] [--session-after-ms N] -- RELAY_CLIENT_ARGS...
 *     listens on 127.0.0.1:PORT ("the PSP is plugged in"; --plug-after-ms waits first);
 *     once GBAdhoc Link answers (HELLO_ACK), runs relay_client with the rest of the
 *     arguments (--session-after-ms: plugged in but no online session, no HELLO, that long
 *     first: the PSP sitting in its Online menu); then stays plugged in --hold-ms (default 0),
 *     says BYE and unplugs.
 *   --check-server: after the session, the server check a PSP makes of its configured server
 *     (GLW_LOCALQ, un_server_pick), answered by the app's core from Windows' UDP table: the
 *     app's own relay (relay_client's --server port) is "this PC, busy", a loopback port nothing
 *     holds "this PC, free" (which falls back to "localhost" at the relay's port), 192.0.2.1
 *     (RFC 5737) "not this PC".  Prints "fakepsp: server check ... PASS" or FAIL.
 * Exit: relay_client's code (0 = its session passed). */
#include "../../third_party/gbadhoc-link/psp/usbnet/usbnet_core.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int relay_client_main(int argc, char **argv);

static union { gl_link L; uint8_t b[48 * 1024]; } __attribute__((aligned(64))) F_block;
static un_core F_core;
static SOCKET F_listen = INVALID_SOCKET, F_cable = INVALID_SOCKET;
static uint16_t F_seq;
static int F_up;

static uint64_t now_us(void)
{
   static LARGE_INTEGER f;
   LARGE_INTEGER c;
   if (!f.QuadPart)
      QueryPerformanceFrequency(&f);
   QueryPerformanceCounter(&c);
   return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000u + (uint64_t)(c.QuadPart % f.QuadPart) * 1000000u / (uint64_t)f.QuadPart;
}

static int send_all(const uint8_t *b, int n)
{
   while (n > 0)
   {
      int r = send(F_cable, (const char *)b, n, 0);
      if (r <= 0)
         return -1;
      b += r;
      n -= r;
   }
   return 0;
}

static int recv_all(uint8_t *b, int n)
{
   while (n > 0)
   {
      int r = recv(F_cable, (char *)b, n, 0);
      if (r <= 0)
         return -1;
      b += r;
      n -= r;
   }
   return 0;
}

static void unplug(void)
{
   if (F_cable != INVALID_SOCKET)
      closesocket(F_cable);
   F_cable = INVALID_SOCKET;
   F_block.L.state = GLS_WAITING;
}

/* the kernel module's work, both ways, once: whole records out in transfers, transfers in */
static void pump(void)
{
   uint8_t buf[GLW_XFER_MAX + 4];
   uint32_t n;
   if (F_cable == INVALID_SOCKET)
   {
      u_long nb = 1;
      F_cable = accept(F_listen, NULL, NULL);
      if (F_cable == INVALID_SOCKET)
         return;
      nb = 0;
      ioctlsocket(F_cable, FIONBIO, &nb);
      {
         int one = 1;
         setsockopt(F_cable, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
      }
      F_block.L.state = GLS_LINKED;
      F_block.L.speed = 2;
      F_block.L.attach_n++;
      printf("fakepsp: the PC opened the cable\n");
      fflush(stdout);
   }
   while ((n = gl_batch_from_tx(&F_block.L, &F_block.L, buf + 4, F_seq++)) != 0)
   {
      buf[0] = (uint8_t)n;
      buf[1] = (uint8_t)(n >> 8);
      buf[2] = buf[3] = 0;
      F_block.L.tx_n++;
      if (send_all(buf, (int)n + 4) != 0)
      {
         unplug();
         return;
      }
   }
   for (;;)
   {
      fd_set rf;
      struct timeval tv = { 0, 0 };
      uint8_t h[4];
      FD_ZERO(&rf);
      FD_SET(F_cable, &rf);
      if (select(0, &rf, NULL, NULL, &tv) <= 0)
         break;
      if (recv_all(h, 4) != 0)
      {
         unplug();
         return;
      }
      n = (uint32_t)h[0] | (uint32_t)h[1] << 8;
      if (n > GLW_XFER_MAX || recv_all(buf, (int)n) != 0)
      {
         unplug();
         return;
      }
      gl_rx_store(&F_block.L, &F_block.L, buf, n, (uint32_t)now_us());
   }
}

static void idle(void *u)
{
   (void)u;
   pump();
   Sleep(1);
}

static int up(void)
{
   char why[96];
   if (F_up)
      return 0;
   if (un_wait_up(&F_core, 20000, why, sizeof(why)) != 0)
   {
      printf("fakepsp: link not up: %s\n", why);
      return -1;
   }
   F_up = 1;
   printf("fakepsp: GBAdhoc Link answered (helper %s)\n", F_core.helper_ver);
   fflush(stdout);
   return 0;
}

/* ---- the BSD names relay_client.c calls (fp_rename.h) ------------------------------ */
int fp_socket(int d, int t, int p)
{
   (void)d; (void)t; (void)p;
   return up() == 0 ? un_socket(&F_core) : -1;
}
int fp_bind(int fd, const struct sockaddr *a, int al)
{
   (void)al;
   return un_bind(&F_core, fd, ntohs(((const struct sockaddr_in *)a)->sin_port));
}
int fp_sendto(int fd, const void *b, size_t n, int fl, const struct sockaddr *a, int al)
{
   const struct sockaddr_in *s = (const struct sockaddr_in *)a;
   (void)fl; (void)al;
   return un_sendto(&F_core, fd, s->sin_addr.s_addr, ntohs(s->sin_port), b, n);
}
int fp_recvfrom(int fd, void *b, size_t cap, int fl, struct sockaddr *a, int *al)
{
   struct sockaddr_in *s = (struct sockaddr_in *)a;
   uint32_t ip = 0;
   uint16_t port = 0;
   int r;
   (void)fl;
   pump();
   r = un_recvfrom(&F_core, fd, &ip, &port, b, cap);
   if (r < 0)
      return -1;
   if (s && al && *al >= (int)sizeof(*s))
   {
      memset(s, 0, sizeof(*s));
      s->sin_family = AF_INET;
      s->sin_addr.s_addr = ip;
      s->sin_port = htons(port);
      *al = sizeof(*s);
   }
   return r;
}
int fp_setsockopt(int fd, int lv, int opt, const void *v, int vl)
{
   (void)vl;
   if (lv == SOL_SOCKET && opt == SO_BROADCAST)
      return un_set_broadcast(&F_core, fd, v && *(const int *)v);
   return 0;
}
int fp_getsockname(int fd, struct sockaddr *a, int *al)
{
   struct sockaddr_in *s = (struct sockaddr_in *)a;
   if (!un_is_fd(fd) || !al || *al < (int)sizeof(*s))
      return -1;
   memset(s, 0, sizeof(*s));
   s->sin_family = AF_INET;
   s->sin_addr.s_addr = un_pc_ip(&F_core);
   s->sin_port = htons(un_port(&F_core, fd));
   *al = sizeof(*s);
   return 0;
}
int fp_connect(int fd, const struct sockaddr *a, int al)
{
   (void)a; (void)al;
   return un_is_fd(fd) ? 0 : -1;
}
int fp_close(int fd) { return un_is_fd(fd) ? un_close(&F_core, fd) : closesocket((SOCKET)fd); }
int fp_fcntl(int fd, int cmd, int fl) { (void)fd; (void)cmd; (void)fl; return 0; }
int fp_usleep(unsigned us)
{
   pump();
   Sleep(us >= 1000 ? us / 1000 : 1);
   return 0;
}

static const char *const k_ans[] = { "unknown", "not", "busy", "free" };

static void server_check(uint16_t relay_port)
{
   const uint32_t lo = htonl(INADDR_LOOPBACK);
   struct sockaddr_in a;
   int al = sizeof(a), busy, fr, nt, pick;
   uint32_t ip = lo;
   uint16_t freep, port;
   SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
   memset(&a, 0, sizeof(a));
   a.sin_family = AF_INET;
   a.sin_addr.s_addr = lo;
   bind(s, (struct sockaddr *)&a, sizeof(a));
   getsockname(s, (struct sockaddr *)&a, &al);
   freep = ntohs(a.sin_port);
   closesocket(s);
   busy = un_localq(&F_core, lo, relay_port, 2000);
   fr = un_localq(&F_core, lo, freep, 2000);
   nt = un_localq(&F_core, inet_addr("192.0.2.1"), 40000, 2000);
   port = freep;
   pick = un_server_pick(&F_core, &ip, &port, "localhost", relay_port, 2000, 5000);
   printf("fakepsp: server check caps=%u relay=%s free=%s 192.0.2.1=%s pick=%d -> %u: %s\n",
          (unsigned)F_core.helper_caps, k_ans[busy & 3], k_ans[fr & 3], k_ans[nt & 3], pick,
          (unsigned)port,
          busy == GLW_LOCAL_BUSY && fr == GLW_LOCAL_FREE && nt == GLW_LOCAL_NOT && pick == 1 &&
          ip == lo && port == relay_port ? "PASS" : "FAIL");
   fflush(stdout);
}

int main(int argc, char **argv)
{
   WSADATA w;
   struct sockaddr_in a;
   un_hooks h;
   int port = 0, hold = 0, plug_after = 0, session_after = 0, check = 0, i, j, rc;
   uint16_t relay_port = 0;
   u_long nb = 1;
   uint64_t t0;
   for (i = 1; i < argc && strcmp(argv[i], "--"); i++)
   {
      if (!strcmp(argv[i], "--cable") && i + 1 < argc) port = atoi(argv[++i]);
      else if (!strcmp(argv[i], "--hold-ms") && i + 1 < argc) hold = atoi(argv[++i]);
      else if (!strcmp(argv[i], "--plug-after-ms") && i + 1 < argc) plug_after = atoi(argv[++i]);
      else if (!strcmp(argv[i], "--session-after-ms") && i + 1 < argc) session_after = atoi(argv[++i]);
      else if (!strcmp(argv[i], "--check-server")) check = 1;
   }
   for (j = i; j + 1 < argc; j++)
      if (!strcmp(argv[j], "--server") && strchr(argv[j + 1], ':'))
         relay_port = (uint16_t)atoi(strchr(argv[j + 1], ':') + 1);
   if (!port || i >= argc)
   {
      fprintf(stderr, "usage: fakepsp --cable PORT [--hold-ms N] [--plug-after-ms N] -- relay_client args\n");
      return 2;
   }
   WSAStartup(MAKEWORD(2, 2), &w);
   timeBeginPeriod(1);
   if (plug_after)
      Sleep((DWORD)plug_after);
   F_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   memset(&a, 0, sizeof(a));
   a.sin_family = AF_INET;
   a.sin_port = htons((u_short)port);
   a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   if (bind(F_listen, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(F_listen, 1) != 0)
   {
      fprintf(stderr, "fakepsp: cannot listen on 127.0.0.1:%d\n", port);
      return 2;
   }
   ioctlsocket(F_listen, FIONBIO, &nb);
   printf("fakepsp: plugged in (127.0.0.1:%d)\n", port);
   fflush(stdout);
   memset(&h, 0, sizeof(h));
   h.now_us = now_us;
   h.idle = idle;
   un_init(&F_core, &F_block.L, sizeof(F_block), &h, (uint32_t)now_us() | 1u, "fakepsp-1");
   F_block.L.state = GLS_WAITING;
   t0 = now_us();
   while (now_us() - t0 < (uint64_t)session_after * 1000u)
      idle(NULL);
   /* relay_client's own argv: its name, then what follows "--" */
   argv[i] = argv[0];
   rc = relay_client_main(argc - i, argv + i);
   printf("fakepsp: session over (relay_client %d); usb rtt %u us, tx %u records, rx %u batches\n", rc,
          un_rtt_us(&F_core), F_core.tx_rec, F_core.rx_batch);
   fflush(stdout);
   if (check && relay_port)
      server_check(relay_port);
   t0 = now_us();
   while (now_us() - t0 < (uint64_t)hold * 1000u)
   {
      un_service(&F_core);
      idle(NULL);
   }
   un_bye(&F_core);
   pump();
   Sleep(50);
   unplug();
   closesocket(F_listen);
   printf("fakepsp: unplugged\n");
   return rc;
}
