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

// ---- The app updates itself; the runtime does not --------------------------------------------------------------
// This bundle is two things: the runtime, and AnantPlay's APK (with a macOS WARP helper in it). The APK is what
// changes with every AnantPlay release, so a newer one is fetched in the background and used from the next launch:
// kept in <data>/update, never written into the bundle (that would break its signature). A release says which
// runtime it needs (RUNTIME_LEVEL); one that needs a newer runtime is not taken, and a notification says to download
// the new app.
// Each release of AnantPlay/mac carries two files for this: mac-update.txt (version=, runtime=, sha256=) and
// AnantPlay-Mac.apk. ANANTPLAY_UPDATE_URL names another place to fetch them from (to test); ANANTPLAY_UPDATE=0 turns
// the check off.
#ifndef ANANTPLAY_VERSION
#define ANANTPLAY_VERSION "0"   // the version of the APK in the bundle (anantplay/build.sh passes it)
#endif
#define RUNTIME_LEVEL 2         // raise when an APK starts to need something new from the runtime in this bundle

// a.b.c compared as numbers: <0, 0, >0
static int vercmp(const char *a, const char *b) {
    int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
    sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

// $1 data dir, $2 the version in use, $3 this bundle's runtime level. At most one check in 6 hours.
static const char UPDATE_SCRIPT[] =
    "set -u\n"
    "D=\"$1/update\"; CUR=$2; LEVEL=$3\n"
    "BASE=${ANANTPLAY_UPDATE_URL:-https://github.com/AnantPlay/mac/releases/latest/download}\n"
    "mkdir -p \"$D\" || exit 0\n"
    "[ -n \"$(find \"$D/checked\" -mmin -360 2>/dev/null)\" ] && [ -z \"${ANANTPLAY_UPDATE_URL:-}\" ] && exit 0\n"
    "M=$(curl -fsSL --max-time 30 \"$BASE/mac-update.txt\") || { echo \"AnantPlay update: no answer from $BASE\"; exit 0; }\n"
    "touch \"$D/checked\"\n"
    "val() { printf '%s\\n' \"$M\" | sed -n \"s/^$1=//p\" | head -1 | tr -cd '0-9a-f.'; }\n"
    "NEW=$(val version); NEED=$(val runtime); SUM=$(val sha256)\n"
    "[ -n \"$NEW\" ] && [ ${#SUM} = 64 ] || { echo 'AnantPlay update: the release has no usable mac-update.txt'; exit 0; }\n"
    "[ \"$NEW\" != \"$CUR\" ] && [ \"$(printf '%s\\n%s\\n' \"$NEW\" \"$CUR\" | sort -V | tail -1)\" = \"$NEW\" ] || exit 0\n"
    "if [ \"${NEED:-1}\" -gt \"$LEVEL\" ]; then\n"
    "  echo \"AnantPlay update: $NEW needs a newer AnantPlay for Mac (runtime $NEED, this one is $LEVEL)\"\n"
    "  [ \"$(cat \"$D/told\" 2>/dev/null)\" = \"$NEW\" ] || /usr/bin/osascript -e \"display notification \\\"AnantPlay $NEW needs a new "
        "AnantPlay for Mac. Download it from github.com/AnantPlay/mac/releases\\\" with title \\\"AnantPlay\\\"\" >/dev/null 2>&1\n"
    "  echo \"$NEW\" > \"$D/told\"; exit 0\n"
    "fi\n"
    "curl -fsSL --max-time 600 -o \"$D/new.apk\" \"$BASE/AnantPlay-Mac.apk\" || { rm -f \"$D/new.apk\"; exit 0; }\n"
    "[ \"$(shasum -a 256 \"$D/new.apk\" | cut -d' ' -f1)\" = \"$SUM\" ] || { echo 'AnantPlay update: the download does not match its checksum'; rm -f \"$D/new.apk\"; exit 0; }\n"
    "mv -f \"$D/new.apk\" \"$D/AnantPlay.apk\" && echo \"$NEW\" > \"$D/version\" && echo \"AnantPlay update: $NEW is ready, used from the next launch\"\n";

// Starts the check and returns at once. The checker is handed to launchd (a second fork), so it is nobody's zombie
// when this process becomes the runtime.
static void checkForUpdate(const char *data, const char *current) {
    const char *off = getenv("ANANTPLAY_UPDATE");
    if (off && off[0] == '0') return;
    pid_t pid = fork();
    if (pid < 0) return;
    if (pid == 0) {
        if (fork() == 0) {
            setsid();
            char level[16];
            snprintf(level, sizeof level, "%d", RUNTIME_LEVEL);
            execl("/bin/sh", "sh", "-c", UPDATE_SCRIPT, "anantplay-update", data, current, level, (char *) NULL);
        }
        _exit(0);
    }
    int st;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) { }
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
    // One data folder for the app, whatever its version: the runtime's folder per version (made for keeping two versions of
    // a game side by side) started every update with empty settings.
    setenv("MACAPK_DATA_BY_PACKAGE", "1", 1);

    // A newer APK fetched by an earlier launch is the one to run. One that is not newer than the bundle's (a new
    // AnantPlay for Mac was installed over this one) is thrown away.
    char upApk[PATH_MAX], upVer[PATH_MAX], version[64];
    snprintf(upApk, sizeof upApk, "%s/update/AnantPlay.apk", data);
    snprintf(upVer, sizeof upVer, "%s/update/version", data);
    slurp(upVer, version, sizeof version);
    version[strcspn(version, "\r\n ")] = 0;
    struct stat us;
    if (version[0] && stat(upApk, &us) == 0 && vercmp(version, ANANTPLAY_VERSION) > 0) {
        snprintf(apk, sizeof apk, "%s", upApk);
        fprintf(stderr, "AnantPlay: using the updated APK %s (the bundle has %s)\n", version, ANANTPLAY_VERSION);
    } else {
        if (version[0]) { unlink(upApk); unlink(upVer); }
        snprintf(version, sizeof version, "%s", ANANTPLAY_VERSION);
    }
    checkForUpdate(data, version);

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
