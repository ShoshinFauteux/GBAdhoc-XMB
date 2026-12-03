# psp/Makefile -- GBAdhoc XMB, the standalone PSP app that makes a
# game's own XMB entry (docs/XMB-LAUNCH.md).  Build in the pspdev image:
#   docker run --rm -v <repo>:/build -w /build/psp pspdev/pspdev make
# Generated headers (commit them; regenerate with the tools/ scripts):
#   gen/xmb_fonts.h  tools/bake_fonts.py     gen/xmb_art.h  tools/bake_art.py
#   gen/xmb_names.h  tools/make_names.py     gen/launcher_pbp.h tools/embed_launcher.py
#
# LIBS names only what neither psp-gcc's spec (-lpsputility -lpsprtc
# -lpspnet_inet -lpspnet_resolver) nor build.mak's tail (-lpspnet
# -lpspnet_apctl) already links (memory: psp-stub-order-trap).
ifeq ($(XMB_NETDIAG),1)
# make XMB_NETDIAG=1: not the app but "GBAdhoc XMB Net Test", the art-speed
# diagnostic (netdiag/netdiag.h), built in netdiag/ with its own objects;
# its EBOOT goes to PSP/GAME/GBAdhocXMBNetTest/.  XMB_NETTEST=1 as well: the
# test build for tools/ndserver.py.  Never in a release of the app.
.PHONY: all clean
all:
	$(MAKE) -C netdiag XMB_NETTEST=$(XMB_NETTEST)
clean:
	$(MAKE) -C netdiag clean
else
TARGET = xmbapp
OBJS   = main.o gfx.o theme.o ui.o ui_kit.o jobs.o model.o names.o art.o util.o net.o xw_core_psp.o newconn.o newconn_stubs.o
CFLAGS = -O2 -G0 -MMD -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-missing-field-initializers
# make XMB_DEMO=1: the README's recordings (main.c, DEMO); never in a release
# make XMB_NETTEST=1: art URLs may be pointed at a local test server
# (xmbapp-harness.ini: art_base = http://127.0.0.1:PORT); never in a release
ifeq ($(XMB_NETTEST),1)
CFLAGS += -DXMB_NETTEST
endif
ifeq ($(XMB_DEMO),1)
CFLAGS += -DXMB_DEMO
endif
# make XMB_GO_SIM=1: tests only, a PSP Go in PPSSPP (shared/tests/psp_go_sim.h,
# tools/test_categories.sh); never in a release
ifeq ($(XMB_GO_SIM),1)
CFLAGS += -DXMB_GO_SIM -include ../shared/tests/psp_go_sim.h
endif
# make XMB_LABTEST=1: the GBAdhoc Lab's hardware fixtures (labtest.c); never in a release
# make XMB_LABTEST=1 XMB_LAB_PERF=1: a profiling kit for the Lab (main.c: on the library it
# cycles the themes and leaves parts of the drawing out, logging the frame work of each)
ifeq ($(XMB_LAB_PERF),1)
CFLAGS += -DXMB_LAB_PERF
endif
ifeq ($(XMB_LABTEST),1)
CFLAGS += -DXMB_LABTEST

OBJS   += labtest.o
LIBS_LAB = -lpspsystemctrl_user
endif
ASFLAGS = $(CFLAGS)
LDFLAGS = -Wl,-Map,xmbapp.map
LIBS   = -lpspgu -lmbedtls -lmbedx509 -lmbedcrypto -lz -lm -lpspwlan -lpsppower $(LIBS_LAB)
EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = GBAdhoc XMB
PSP_EBOOT_ICON  = assets/ICON0.PNG
PSP_EBOOT_PIC1  = assets/PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

check: EBOOT.PBP
	@! grep -q "fixup-imports" build.log 2>/dev/null

-include $(OBJS:.o=.d)
endif
