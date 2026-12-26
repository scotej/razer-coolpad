#include "mac.h"
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

const char *file_path(file_kind k) {
    static char path[6][PATH_MAX];
    static const char *tail[] = {
        "Library/Application Support/coolpad", "Library/Application Support/coolpad/config",
        "Library/Application Support/coolpad/state", "Library/Application Support/coolpad/lock",
        "Library/Logs/coolpad.log", "Library/LaunchAgents/" LABEL ".plist",
    };
    if (!*path[k]) {
        const char *home = getenv("HOME");
        struct passwd *pw = home && *home == '/' ? NULL : getpwuid(getuid());
        snprintf(path[k], PATH_MAX, "%s/%s", pw ? pw->pw_dir : home, tail[k]);
    }
    return path[k];
}

bool file_read(const char *path, char *out, size_t size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, out, size - 1);
    close(fd);
    out[n > 0 ? n : 0] = 0;
    return n >= 0;
}

bool file_write(const char *path, const char *text) {
    char temp[PATH_MAX];
    if (snprintf(temp, sizeof temp, "%s.new", path) >= (int)sizeof temp) return false;
    int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    size_t len = strlen(text);
    bool ok = write(fd, text, len) == (ssize_t)len;
    ok = close(fd) == 0 && ok && rename(temp, path) == 0;
    if (!ok) unlink(temp);
    return ok;
}

bool files_prepare(void) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", file_path(FILE_DIR));
    for (char *p = dir + 1; (p = strchr(p, '/')); p++) { *p = 0; mkdir(dir, 0755); *p = '/'; }
    return mkdir(dir, 0755) == 0 || errno == EEXIST;
}

int lock_take(void) {
    int fd = open(file_path(FILE_LOCK), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB)) { close(fd); return -1; }
    return fd;
}

bool settings_load(settings *s, fault *why) {
    char text[4096];
    *s = settings_default();
    if (!file_read(file_path(FILE_CONFIG), text, sizeof text)) return true;
    return settings_parse(text, s, why->text, sizeof why->text);
}

bool settings_save(const settings *s) {
    char text[1024];
    return settings_format(s, text, sizeof text) < sizeof text && file_write(file_path(FILE_CONFIG), text);
}
