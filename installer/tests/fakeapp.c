/* stand-in for a running GBAdhoc XMB: its single-instance mutex, its window class, and
 * WM_APP + 6 (WM_APP_QUIT in desktop/host.c) to quit.  "stubborn" ignores the message. */
#include <windows.h>
#include <stdio.h>
static int stubborn;
static void note(const char *s) { FILE *f = fopen("C:\\fakeapp.log", "a"); if (f) { fprintf(f, "%s\n", s); fclose(f); } }
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
   if (m == WM_APP + 6) { note(stubborn ? "got WM_APP+6, ignoring it" : "got WM_APP+6, quitting"); if (!stubborn) DestroyWindow(h); return 0; }
   if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
   return DefWindowProcW(h, m, w, l);
}
int WINAPI WinMain(HINSTANCE hi, HINSTANCE p, LPSTR cmd, int show)
{
   WNDCLASSW wc = {0}; MSG msg; HANDLE mx;
   (void)p; (void)show;
   stubborn = cmd && strstr(cmd, "stubborn") != NULL;
   mx = CreateMutexW(NULL, TRUE, L"Local\\GBAdhocXMB.Desktop");
   wc.lpfnWndProc = wp; wc.hInstance = hi; wc.lpszClassName = L"GBAdhocXMB";
   RegisterClassW(&wc);
   CreateWindowExW(0, L"GBAdhocXMB", L"GBAdhoc XMB", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, hi, NULL);
   note(stubborn ? "started (stubborn)" : "started");
   while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
   note("exited");
   CloseHandle(mx);
   return 0;
}
