# launcher/tests/probe -- a stand-in GBAdhoc for launcher/tests/test_launch.sh
# (writes its argv to ms0:/probe.txt).  docker run ... pspdev/pspdev make
TARGET = probe
OBJS   = main.o
CFLAGS = -O2 -G0 -Wall -Wextra
ASFLAGS = $(CFLAGS)
EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = GBAdhoc (launcher test probe)

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
