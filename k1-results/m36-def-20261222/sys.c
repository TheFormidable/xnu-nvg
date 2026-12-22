#include <stdio.h>
#include <string.h>
static int is_sys(const char *path)
{
#ifdef __APPLE__
    if (!strncmp(path, "/System/Applications/", 21) || !strncmp(path, "/usr/local/", 11)) return 0;
    return !strncmp(path, "/System/", 8) || !strncmp(path, "/usr/", 5) || !strncmp(path, "/Library/Apple/", 15);
#else
    return 0;
#endif
}
int main(void) {
  const char *p[] = { "/System/Library/PrivateFrameworks/SkyLight.framework/Resources/WindowServer", "/System/Library/CoreServices/Finder.app/Contents/MacOS/Finder",
    "/System/Library/CoreServices/Dock.app/Contents/MacOS/Dock", "/usr/libexec/trustd", "/usr/sbin/coreaudiod", "/Library/Apple/System/Library/CoreServices/XProtect.app/Contents/MacOS/XProtect",
    "/System/Applications/Chess.app/Contents/MacOS/Chess", "/usr/local/bin/foo", "/Applications/AngryBirdsReloaded.app/Contents/MacOS/AngryBirdsReloaded",
    "/Users/ike/xnu-nvg-work/wt-metal13/build/m36def/nvgmetal-build/nvgmetal_rt", 0 };
  for (int i = 0; p[i]; i++) printf("%-12s %s\n", is_sys(p[i]) ? "sistema(off)" : "app(on)", p[i]);
}
