# netdiag/Makefile -- "GBAdhoc XMB Net Test" (netdiag.h), the art-speed
# diagnostic.  Build it from psp/ (build.sh netdiag | netdiag-test):
#   make XMB_NETDIAG=1                  the owner's kit: the real art hosts
#   make XMB_NETDIAG=1 XMB_NETTEST=1    test build: netdiag-test.ini maps the
#                                       hosts to tools/ndserver.py (never shipped)
# Objects and the EBOOT live here, apart from the app's: the shared sources
# (net.c with XMB_NETDIAG, art.c, gfx.c ...) are compiled again with this
# folder's flags, so no object of the app is ever linked in (or the reverse).
# Switching between the two builds needs `make clean` (build.sh does it).
TARGET = netdiag
vpath %.c ..
OBJS   = nd_main.o nd_tests.o net.o art.o util.o gfx.o theme.o xw_core_psp.o
CFLAGS = -O2 -G0 -MMD -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-missing-field-initializers \
         -DXMB_NETDIAG
ifeq ($(XMB_NETTEST),1)
CFLAGS += -DXMB_NETTEST
endif
ASFLAGS = $(CFLAGS)
LDFLAGS = -Wl,-Map,netdiag.map
# as psp/Makefile: only what psp-gcc's spec and build.mak do not already link
LIBS   = -lpspgu -lmbedtls -lmbedx509 -lmbedcrypto -lz -lm -lpspwlan -lpsppower
EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = GBAdhoc XMB Net Test
PSP_EBOOT_ICON  = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

-include $(OBJS:.o=.d)
