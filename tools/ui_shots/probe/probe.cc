#include <cstdio>
#include "gui/config_dialog/full_screen.cc"
int main(int argc, char** argv) {
  QUERY_USER_NOTIFICATION_STATE s = QUNS_NOT_PRESENT;
  SHQueryUserNotificationState(&s);
  HWND f = GetForegroundWindow();
  wchar_t c[64] = {}; GetClassNameW(f, c, 64);
  RECT r = {}; GetWindowRect(f, &r);
  FILE* o = fopen(argv[1], "w");
  fprintf(o, "full screen: %s  (windows says %d, front %ls %ld,%ld,%ld,%ld zoomed %d)", mozc::gui::SakiyomiFullScreenAppActive() ? "YES" : "no",
          (int)s, c, r.left, r.top, r.right, r.bottom, IsZoomed(f));
  fclose(o);
}
