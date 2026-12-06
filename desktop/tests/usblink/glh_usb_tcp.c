/* glh_usb_tcp.c -- TESTS ONLY: GBAdhoc Link's USB layer (glh_usb.h) over a loopback TCP
 * stream instead of libusb, so the whole app (desktop/build.sh fakeusb ->
 * GBAdhoc-XMB-fakeusb.exe) runs the real embedded link -- glh_link.c's threads, glh_core.c's
 * sockets, usblink.c's status, the page -- against a simulated PSP (fakepsp.c), which
 * runs the PSP's own side of the cable (usbnet_core.c) and GBAdhoc's relay client.
 *
 * "The PSP is plugged in" = fakepsp listens on 127.0.0.1:XMB_FAKE_USB_PORT.  Each USB
 * transfer is one frame: u32 little-endian length, then the bytes.  The core's 100 ms
 * read timeout and 250 ms open retry behave as with libusb.
 *   XMB_FAKE_USB_MODE=nodriver   the device is there but has no driver (the core's
 *                                NODRIVER state, with libusb's own words)
 *   XMB_FAKE_USB_MODE=busy       another program holds it
 * Never in a shipped build: build.sh links it only into GBAdhoc-XMB-fakeusb.exe. */
#include "glh_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SOCK(u) ((SOCKET)(intptr_t)(u)->h)

static unsigned short port_of(void)
{
   const char *p = getenv("XMB_FAKE_USB_PORT");
   return (unsigned short)(p ? atoi(p) : 0);
}

int glh_usb_init(glh_usb *u, uint16_t vid, uint16_t pid)
{
   memset(u, 0, sizeof(*u));
   u->vid = vid;
   u->pid = pid;
   glh_mutex_init(&u->wmu);
   return 0;
}

int glh_usb_open(glh_usb *u)
{
   struct sockaddr_in a;
   SOCKET s;
   const char *mode = getenv("XMB_FAKE_USB_MODE");
   unsigned short port = port_of();
   u->why[0] = 0;
   if (!port)
      return GLH_USB_ABSENT;
   s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   if (s == INVALID_SOCKET)
      return GLH_USB_ABSENT;
   memset(&a, 0, sizeof(a));
   a.sin_family = AF_INET;
   a.sin_port = htons(port);
   a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0)
   {
      closesocket(s);
      return GLH_USB_ABSENT;
   }
   if (mode && !strcmp(mode, "nodriver"))
   {
      closesocket(s);
      snprintf(u->why, sizeof(u->why), "no WinUSB driver for the PSP yet (see INSTALL.txt)");
      return GLH_USB_NODRIVER;
   }
   if (mode && !strcmp(mode, "busy"))
   {
      closesocket(s);
      snprintf(u->why, sizeof(u->why), "the PSP is in use by another program: LIBUSB_ERROR_BUSY");
      return GLH_USB_BUSY;
   }
   {
      int one = 1;
      setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
   }
   u->h = (void *)(intptr_t)s;
   u->speed = 3;
   u->dead = 0;
   return GLH_USB_OK;
}

static int recv_all(SOCKET s, uint8_t *b, int n)
{
   int got = 0;
   while (got < n)
   {
      int r = recv(s, (char *)b + got, n - got, 0);
      if (r <= 0)
         return -1;
      got += r;
   }
   return 0;
}

int glh_usb_read(glh_usb *u, uint8_t *buf, uint32_t cap, unsigned timeout_ms)
{
   fd_set rf;
   struct timeval tv;
   uint8_t h[4];
   uint32_t n;
   if (!u->h || u->dead)
      return -1;
   FD_ZERO(&rf);
   FD_SET(SOCK(u), &rf);
   tv.tv_sec = timeout_ms / 1000;
   tv.tv_usec = (timeout_ms % 1000) * 1000;
   if (select(0, &rf, NULL, NULL, &tv) <= 0)
      return 0;
   if (recv_all(SOCK(u), h, 4) != 0)
   {
      u->dead = 1;
      return -1;
   }
   n = (uint32_t)h[0] | (uint32_t)h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24;
   if (n > cap || recv_all(SOCK(u), buf, (int)n) != 0)
   {
      u->dead = 1;
      return -1;
   }
   return (int)n;
}

int glh_usb_write(void *p, const uint8_t *buf, uint32_t n)
{
   glh_usb *u = (glh_usb *)p;
   uint8_t f[4 + 2048 + 64];
   int r;
   if (!u->h || u->dead || n > sizeof(f) - 4)
      return -1;
   f[0] = (uint8_t)n;
   f[1] = (uint8_t)(n >> 8);
   f[2] = (uint8_t)(n >> 16);
   f[3] = (uint8_t)(n >> 24);
   memcpy(f + 4, buf, n);
   glh_lock(&u->wmu);
   r = send(SOCK(u), (const char *)f, (int)(n + 4), 0);
   glh_unlock(&u->wmu);
   if (r != (int)(n + 4))
   {
      u->dead = 1;
      return -1;
   }
   return 0;
}

void glh_usb_close(glh_usb *u)
{
   if (u->h)
   {
      closesocket(SOCK(u));
      u->h = NULL;
   }
}

void glh_usb_exit(glh_usb *u) { glh_usb_close(u); }
