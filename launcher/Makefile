# launcher/Makefile -- the per-game XMB launcher (GBAdhoc issue #29,
# docs/XMB-LAUNCH.md).  Build in the pspdev image:
#   docker run --rm -v <repo>:/build -w /build/launcher pspdev/pspdev make
# The EBOOT.PBP built here is the TEMPLATE the entry makers (desktop/, psp/, tools/xw_cli.c)
# take DATA.PSP from; each entry gets its own PARAM.SFO, ICON0 and PIC1.
TARGET = launcher
OBJS   = main.o
# rom_resolve.h and text_fold.h: ../shared here; beside main.c in the tests' copies
CFLAGS = -O2 -G0 -Wall -Wextra -I../shared -I.
# make XMB_DEMO=1: the README recording's launcher (main.c); never a release, never embedded
ifeq ($(XMB_DEMO),1)
CFLAGS += -DXMB_DEMO
endif
# make XMB_DEMO=1 XMB_GO_SIM=1: tests only, a PSP Go in PPSSPP (shared/tests/psp_go_sim.h)
ifeq ($(XMB_GO_SIM),1)
GO_SIM_H ?= ../shared/tests/psp_go_sim.h
CFLAGS += -DXMB_GO_SIM -include $(GO_SIM_H)
endif
ASFLAGS = $(CFLAGS)
LIBS   = -lpspsystemctrl_user
EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = GBAdhoc game

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
