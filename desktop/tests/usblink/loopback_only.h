/* loopback_only.h -- TESTS ONLY: force-included into GBAdhoc Link's core (glh_core.c) for
 * GBAdhoc-XMB-fakeusb.exe (build.sh fakeusb), so the sockets it opens for the simulated PSP
 * bind 127.0.0.1 instead of every interface.  A test run then listens on nothing a network
 * (or Windows Firewall's first-use prompt) could see, like every other socket in the app's
 * tests.  The shipped app is built without it: a real PSP needs inbound UDP on the LAN for
 * GBAdhoc's direct path. */
#include <winsock2.h>
#undef INADDR_ANY
#define INADDR_ANY INADDR_LOOPBACK
