# AnantPlay for Mac

**AnantPlay on Apple Silicon Macs, as a real Mac app.** No emulator and no virtual machine: AnantPlay runs on
[Mac.apk](https://github.com/kksimp/Mac.apk), which runs Android apps directly on macOS.

> **Early days.** Mac.apk itself is alpha software, so expect rough edges. A release carries the version of the
> AnantPlay it contains.

## What's inside

One app, `AnantPlay.app`, that opens straight into AnantPlay:

- **AnantPlay**, the same app as on Android TV and phones ([AnantPlay/android](https://github.com/AnantPlay/android)).
- **The Mac.apk runtime**, built from this repository, inside the app. Nothing else to install.
- **WARP for the Mac.** AnantPlay's WARP helper is a Linux program on Android, which macOS cannot run. This app
  carries a native macOS build of the same helper, so WARP works here too.

## Requirements

- **macOS 26.4 (Tahoe) or newer.** This is Mac.apk's hard floor.
- **An Apple Silicon Mac** (M1 or newer). Intel Macs can't run it.

## Install

1. Download `AnantPlay-Mac.dmg` from [Releases](https://github.com/AnantPlay/mac/releases) and drag **AnantPlay**
   into **Applications**.
2. **Allow it once.** The app is not notarized by Apple (that needs a paid developer account), so macOS blocks the
   first launch. Open it, then go to *System Settings, Privacy & Security* and click **Open Anyway**. Or run this in
   Terminal:
   ```bash
   xattr -dr com.apple.quarantine /Applications/AnantPlay.app
   ```
3. **The first launch is slow** (up to a minute) while the app prepares itself. After that it starts quickly.

**Updating:** AnantPlay itself updates on its own. At launch the app looks for a newer AnantPlay, fetches it in the
background and uses it from the next launch. Only when a release says it needs a newer Mac app (a notification tells
you) do you download the new `AnantPlay-Mac.dmg` and drag it over the old one. Your settings, history and sources stay
either way (they live in `~/Library/Application Support/AnantPlay`).

## Building

Mac.apk's [BUILDING.md](BUILDING.md) covers the toolchain (Xcode command line tools, `brew install cmake openjdk@21
capstone apktool`) and the one-time framework build. Then:

```bash
runtime/scripts/build.sh          # the runtime
scripts/build_launcher.sh         # Mac.apk.app, which the AnantPlay app is assembled from
anantplay/build.sh 2.25.0         # build/AnantPlay.app and build/AnantPlay-Mac.dmg (needs Go and gh)
```

A release of this repository is `AnantPlay-Mac.dmg` plus the two files an installed app updates from,
`AnantPlay-Mac.apk` and `mac-update.txt` (all three made by `anantplay/build.sh`, in `build/`).

`anantplay/build.sh` downloads that AnantPlay release's TV APK, builds its WARP helper for macOS from the same tag and
swaps it into the APK, puts the runtime, the APK, the AnantPlay icon and name into one bundle, signs it ad hoc and makes
the disk image. Leave the version out to use the newest release. The app keeps its data in
`~/Library/Application Support/AnantPlay` and writes its log to `~/Library/Logs/AnantPlay/anantplay.log`.

## Problems

- **Something in AnantPlay itself** (a site, the player, subtitles): open an issue on
  [AnantPlay/android](https://github.com/AnantPlay/android/issues).
- **Something about the Mac app** (it won't open, windows, keyboard, WARP on the Mac): open an issue
  [here](https://github.com/AnantPlay/mac/issues), with your macOS version and Mac model.

## Based on Mac.apk

This is a fork of [Mac.apk](https://github.com/kksimp/Mac.apk) by Kaleb Simpson. It is not an official Mac.apk build
and is not endorsed by the Mac.apk project; the Mac.apk name and logo belong to that project
([TRADEMARKS.md](TRADEMARKS.md)). The Mac.apk code here is used under the [AGPL-3.0](LICENSE), and so is everything this
fork adds. Third-party components and their licenses are listed in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt),
and the people who built Mac.apk in [CONTRIBUTORS.md](CONTRIBUTORS.md).
