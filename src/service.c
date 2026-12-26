#include "mac.h"
#include <errno.h>
#include <libgen.h>
#include <mach-o/dyld.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

bool own_path(char out[PATH_MAX]) {
    char raw[PATH_MAX];
    uint32_t n = sizeof raw;
    return !_NSGetExecutablePath(raw, &n) && realpath(raw, out);
}

static int launchctl(const char *verb, const char *target, const char *file) {
    char *args[] = {"launchctl", (char *)verb, (char *)target, (char *)file, NULL};
    posix_spawn_file_actions_t quiet;
    posix_spawn_file_actions_init(&quiet);
    posix_spawn_file_actions_addopen(&quiet, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&quiet, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    int status = -1, e = posix_spawn(&pid, "/bin/launchctl", &quiet, NULL, args, environ);
    posix_spawn_file_actions_destroy(&quiet);
    if (e) return -1;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void xml(const char *in, char *out, size_t size) {
    size_t n = 0;
    for (; *in && n + 6 < size; in++) {
        const char *safe = *in == '&' ? "&amp;" : *in == '<' ? "&lt;" : *in == '>' ? "&gt;" : NULL;
        if (safe) n += (size_t)snprintf(out + n, size - n, "%s", safe);
        else out[n++] = *in;
    }
    out[n] = 0;
}

bool service_installed(void) { return access(file_path(FILE_PLIST), F_OK) == 0; }

void service_stop(void) {
    char target[96];
    snprintf(target, sizeof target, "gui/%d/" LABEL, getuid());
    launchctl("bootout", target, NULL);
    // The controller turns the fan off on its way out. Wait for that.
    for (int i = 0, fd; i < 50; i++, usleep(100000)) if ((fd = lock_take()) >= 0) { close(fd); return; }
}

/// macOS starts the controller when the pad is plugged in. It quits by itself when the pad goes away, and an exit
/// status of 0 tells launchd not to bring it back until then.
bool service_install(fault *why) {
    char self[PATH_MAX], program[PATH_MAX], log[PATH_MAX], dir[PATH_MAX], text[8192];
    if (!own_path(self)) { snprintf(why->text, sizeof why->text, "cannot find my own path"); return false; }
    xml(self, program, sizeof program);
    xml(file_path(FILE_LOG), log, sizeof log);
    snprintf(text, sizeof text,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n<dict>\n"
        "\t<key>Label</key><string>" LABEL "</string>\n"
        "\t<key>ProgramArguments</key><array><string>%s</string><string>run</string></array>\n"
        "\t<key>KeepAlive</key><dict><key>SuccessfulExit</key><false/></dict>\n"
        "\t<key>LaunchEvents</key><dict><key>com.apple.iokit.matching</key><dict><key>pad</key><dict>\n"
        "\t\t<key>IOProviderClass</key><string>IOUSBHostDevice</string>\n"
        "\t\t<key>idVendor</key><integer>5426</integer>\n"
        "\t\t<key>idProduct</key><integer>3907</integer>\n"
        "\t\t<key>IOMatchLaunchStream</key><true/>\n"
        "\t</dict></dict></dict>\n"
        "\t<key>EnvironmentVariables</key><dict><key>MallocSpaceEfficient</key><string>1</string></dict>\n"
        "\t<key>StandardOutPath</key><string>%s</string>\n"
        "\t<key>StandardErrorPath</key><string>%s</string>\n"
        "</dict>\n</plist>\n", program, log, log);
    snprintf(dir, sizeof dir, "%s", file_path(FILE_PLIST));
    mkdir(dirname(dir), 0755);
    service_stop();
    if (!file_write(file_path(FILE_PLIST), text)) { snprintf(why->text, sizeof why->text, "cannot write %s", file_path(FILE_PLIST)); return false; }
    char domain[32];
    snprintf(domain, sizeof domain, "gui/%d", getuid());
    int code = -1;
    for (int i = 0; i < 5 && (code = launchctl("bootstrap", domain, file_path(FILE_PLIST))); i++) usleep(500000);
    if (code) snprintf(why->text, sizeof why->text, "launchctl could not start the service (error %d)", code);
    return code == 0;
}
