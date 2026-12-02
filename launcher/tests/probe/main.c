/* launcher/tests/probe/main.c -- a stand-in GBAdhoc for test_launch.sh: it
 * writes the argv the launcher started it with to ms0:/probe.txt (and to
 * stdout), then exits.  Never in a release or an entry. */
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("GBAdhocProbe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

int main(int argc, char *argv[])
{
   char line[512];
   int i, n;
   SceUID fd = sceIoOpen("ms0:/probe.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
   for (i = 0; i < argc; i++)
   {
      n = snprintf(line, sizeof(line), "argv%d=%s\n", i, argv[i] ? argv[i] : "");
      if (n > (int)sizeof(line) - 1)
         n = (int)sizeof(line) - 1;
      if (fd >= 0)
         sceIoWrite(fd, line, (SceSize)n);
      printf("%s", line);
   }
   if (fd >= 0)
      sceIoClose(fd);
   sceKernelExitGame();
   return 0;
}
