// AnantPlay for Mac: the app's own executable. Starts the Mac.apk runtime that sits inside this bundle on the bundled
// AnantPlay APK. Its data lives in ~/Library/Application Support/AnantPlay (the code cache in ~/Library/Caches/AnantPlay,
// the log in ~/Library/Logs/AnantPlay), apart from anything an official Mac.apk install keeps.
//
// The runtime ships inside this bundle (no shared copy to install or keep in step) and is started through a link in
// Contents/MacOS, so the Dock, Cmd-Tab and the menu bar show AnantPlay.
#include <mach-o/dyld.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

static void mkdirs(const char *path) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}

// Runs a program and waits for it; its exit status, or -1 when it could not run.
static int run(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) { execv(argv[0], argv); _exit(127); }
    int st;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void slurp(const char *path, char *out, size_t n) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    size_t r = fread(out, 1, n - 1, f);
    out[r] = 0;
    fclose(f);
}

int main(void) {
    char exe[PATH_MAX], real[PATH_MAX];
    uint32_t size = sizeof exe;
    if (_NSGetExecutablePath(exe, &size) != 0 || !realpath(exe, real)) return 70;
    // .../AnantPlay.app/Contents/MacOS/AnantPlay -> .../AnantPlay.app/Contents
    char contents[PATH_MAX], app[PATH_MAX];
    snprintf(contents, sizeof contents, "%s", real);
    for (int i = 0; i < 2; i++) { char *s = strrchr(contents, '/'); if (s) *s = 0; }
    snprintf(app, sizeof app, "%s", contents);
    { char *s = strrchr(app, '/'); if (s) *s = 0; }

    const char *home = getenv("HOME");
    if (!home) return 71;
    char data[PATH_MAX], root[PATH_MAX], cache[PATH_MAX], logs[PATH_MAX], logFile[PATH_MAX];
    snprintf(data, sizeof data, "%s/Library/Application Support/AnantPlay", home);
    snprintf(root, sizeof root, "%s/android", data);
    snprintf(cache, sizeof cache, "%s/Library/Caches/AnantPlay", home);
    snprintf(logs, sizeof logs, "%s/Library/Logs/AnantPlay", home);
    snprintf(logFile, sizeof logFile, "%s/anantplay.log", logs);
    mkdirs(root);
    mkdirs(cache);
    mkdirs(logs);

    // The log: everything the runtime and the app print. Started over once it passes 20 MB.
    struct stat ls;
    int flags = O_WRONLY | O_CREAT | O_APPEND;
    if (stat(logFile, &ls) == 0 && ls.st_size > 20L * 1024 * 1024) flags |= O_TRUNC;
    int fd = open(logFile, flags, 0644);
    if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }

    char runtime[PATH_MAX], apk[PATH_MAX];
    snprintf(runtime, sizeof runtime, "%s/Resources/macapk-runtime", contents);
    snprintf(apk, sizeof apk, "%s/Resources/AnantPlay.apk", contents);
    setenv("MACAPK_APP_CACHE_DIR", cache, 1);
    setenv("MACAPK_CANONICAL_APP", app, 1);   // where the runtime finds its helpers: this bundle
    // Java heap sized for AnantPlay up front: from the runtime's 128 MB start, the (Serial) collector grew the heap
    // with full collections of 30-45 ms, and one landing mid-scroll was a visible hitch. Measured: no full collection
    // in a session of scrolling, young pauses 1-4 ms, for ~100 MB more memory. Kept if already set (to experiment).
    // Up to 3 GB, of which at most 256 MB young: the runtime's 1 GB with up to 512 MB young left 512 MB for everything
    // that lives long, and every picture's pixels are Java heap here. A grid of big posters filled it (113 pictures of
    // 954x1430 = 616 MB) and the app stopped drawing with OutOfMemoryError. The memory is only taken when used.
    setenv("MACAPK_JVM_OPTS", "-Xms512m -Xmx3g -XX:NewSize=128m -XX:MaxNewSize=256m -XX:MetaspaceSize=256m", 0);
    // Back on the first screen does nothing. Android sends the app to the background there, which the runtime does by
    // hiding the app: on a Mac the window just vanished, which looked like a crash.
    setenv("MACAPK_ROOT_BACK", "stay", 0);

    // A downloaded copy carries the quarantine mark into every file; once you allowed the app, it must not stop the
    // runtime and the WARP helper inside it ("damaged"). Clearing it is what upstream's stub does for its runtime too.
    // Only a copy that carries the mark: walking the whole bundle on every launch is wasted work, and from a
    // protected folder (Desktop, Documents, Downloads) it made macOS ask for that folder after every update.
    if (getxattr(app, "com.apple.quarantine", NULL, 0, 0, 0) >= 0) {
        char *unquarantine[] = {"/usr/bin/xattr", "-dr", "com.apple.quarantine", app, NULL};
        run(unquarantine);
    }

    // Unpack the APK the first time, and again after an update (the APK's size and date changed).
    struct stat as;
    if (stat(apk, &as) != 0) { fprintf(stderr, "AnantPlay: no APK at %s\n", apk); return 72; }
    char want[128], have[128], stampFile[PATH_MAX];
    snprintf(want, sizeof want, "%lld-%ld", (long long) as.st_size, (long) as.st_mtimespec.tv_sec);
    snprintf(stampFile, sizeof stampFile, "%s/apk-stamp", data);
    slurp(stampFile, have, sizeof have);
    if (strcmp(want, have) != 0) {
        fprintf(stderr, "AnantPlay: unpacking %s (%s)\n", apk, want);
        char *extract[] = {runtime, "--apk", apk, "--android-root", root, "--extract-only", NULL};
        if (run(extract) != 0) { fprintf(stderr, "AnantPlay: unpacking failed\n"); return 73; }
        FILE *f = fopen(stampFile, "w");
        if (f) { fputs(want, f); fclose(f); }
    }

    // Started through the link in Contents/MacOS, not its real path: macOS finds an app's name, icon and identity from
    // where its program was started, and only a program in Contents/MacOS counts (from Resources it showed as
    // "macapk-runtime" with no app). The runtime finds its own files from its real path. Upstream's stub does the same.
    char link[PATH_MAX];
    snprintf(link, sizeof link, "%s/MacOS/AnantPlay-runtime", contents);
    fprintf(stderr, "AnantPlay: starting %s\n", link);
    char *argv[] = {link, "--apk", apk, "--android-root", root, NULL};
    execv(link, argv);
    fprintf(stderr, "AnantPlay: could not start the runtime: %s\n", strerror(errno));
    return 74;
}
