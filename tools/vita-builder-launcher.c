/* Linux file managers can run an ELF executable regardless of their text-file settings. */
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    char directory[PATH_MAX];
    ssize_t size = readlink("/proc/self/exe", directory, sizeof(directory) - 1);
    if (size <= 0 || (size_t)size >= sizeof(directory) - 1) return 1;
    directory[size] = '\0';
    char *slash = strrchr(directory, '/');
    if (!slash) return 1;
    *slash = '\0';
    if (chdir(directory) != 0) return 1;
    char script[PATH_MAX];
    const char *entry = access("tools/build-for-vita.sh", R_OK) == 0 ? "tools/build-for-vita.sh" : "race-room.sh";
    if (snprintf(script, sizeof(script), "%s/%s", directory, entry) >= (int)sizeof(script))
        return 1;
    if (isatty(STDIN_FILENO) && isatty(STDOUT_FILENO))
        execl("/bin/bash", "bash", script, (char *)NULL);
    const char *terminals[][2] = {
        {"xdg-terminal-exec", "--"}, {"x-terminal-emulator", "-e"}, {"gnome-terminal", "--"},
        {"konsole", "-e"}, {"kgx", "--"}, {"foot", "--"}, {"kitty", "--"},
        {"alacritty", "-e"}, {"xterm", "-e"}
    };
    for (unsigned i = 0; i < sizeof(terminals) / sizeof(terminals[0]); ++i)
        execlp(terminals[i][0], terminals[i][0], terminals[i][1], "/bin/bash", script, (char *)NULL);
    const char *message = "No terminal app was found. See the manual setup in BUILDING.md.";
    fprintf(stderr, "%s\n", message);
    execlp("zenity", "zenity", "--error", "--title=Build for Vita", "--text", message, (char *)NULL);
    return 1;
}
