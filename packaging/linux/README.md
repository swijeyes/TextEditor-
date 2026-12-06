# Linux packaging

`.github/workflows/linux.yml` builds two packages on GitHub Actions and
attaches them to the release:

- **`TextEditor+-<version>-x86_64.AppImage`** — one file that runs on most
  64-bit Linux distributions from 2022 on (glibc 2.35 or later). Make it
  executable (`chmod +x`) and run it. Made with
  [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) and its Qt plugin.
- **`texteditor-plus_<version>_amd64.deb`** — for Debian, Ubuntu and their
  derivatives: `sudo apt install ./texteditor-plus_<version>_amd64.deb`. It
  holds the same self-contained program as the AppImage (Qt and libssh
  included) in `/opt/texteditor-plus`, with the `texteditor-plus` command,
  a menu entry and an icon.

Both are built against libssh 0.12.2, compiled in the workflow from the
release tarball (its SHA-256 is checked), because Ubuntu's own libssh is
older than the 0.11.5 TextEditor+ needs.

`texteditor-plus.desktop` is the menu entry used by both.
