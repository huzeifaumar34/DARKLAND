# Changelog

## 0.11.0

- Side panel for sessions (☰ or swipe from the left edge), with renaming and closing.
- Colour themes: DARKLAND, Dracula, Gruvbox, Solarized dark and Light.
- Use your own .ttf or .otf font.

## 0.10.0

- Access the phone's files: menu, "Access phone files", creates ~/storage.
- Each new version is published on the Releases page.

## 0.9.0

- Terminal: 256 and true colours, background colours, bold and underline, scrolling regions, inserting and deleting, borders, cursor key modes and replies to queries (TERM is now xterm-256color).
- In full-screen programs, swiping sends the arrow keys.
- Arrow and page keys repeat while held.
- Volume down works as CTRL.

## 0.8.0

- Text selection with two handles and a floating menu (copy, paste, select all, share); it scrolls when dragged to an edge. Wrapped lines are copied as one.
- Pasting several lines into bash does not run them until Enter.
- Wake lock button in the notification.
- `clear` also empties the scrollback, which now holds 5000 lines.

## 0.7.2

- Android: with the packages installed, new sessions open in bash. `exit` returns to the DARKLAND shell.
- `nanico` also works inside bash.

## 0.7.1

- Android: added the missing INTERNET permission; no program inside the app could reach the network.
- apt is set up to use the DARKLAND package repository (huzeifaumar34/darkland-packages).

## 0.7.0

- Install the bootstrap (bash, apt, coreutils) from a file: ☰, "Install packages…". Release APK and 32-bit ARM support only. There is no package repository yet.

## 0.6.2

- Android: targetSdk 28, so that binaries installed in the app data directory can run (needed for the apt bootstrap).

## 0.6.1

- nanico is now in English (replace prompt: Y/N/A; config key `numbers`).
- `exit` no longer waits for background jobs.
- Line editing: left/right, Home, End, Delete, Ctrl+A and Ctrl+E.
- Fixed the APK build.

## 0.6.0

- Added: `&&`, `||`, variables, `export`, `unset`, `~`, `*` and `?`, persistent history, Tab completion.

## 0.5.0

- Fixed: a second `dl undo` overwrote the backup and lost data.
- Fixed: Ctrl+C now cancels the copy in `dl save` / `dl undo`.
- Android: the shell runs as its own executable (forkpty + execve).
- Added: pipes, redirection, numbered snapshots, `dl diff`, automatic snapshots.

## 0.3.0 — Initial development milestone
- Added C17 shell core and modular CMake build.
- Added lexer/parser with quotes, escapes, semicolon-separated commands and background marker.
- Added built-ins: help, version, pwd, cd, echo, jobs, wait, kill, clear and exit.
- Added foreground/background process execution.
- Added Android JNI bridge and text-console APK shell.
- Added CTest parser and shell integration tests.
- Added GitHub Actions for Linux, sanitizers, Android APK and Android CLI ABI builds.

## 0.4.0
- Shell runs on a pseudo-terminal: Ctrl+C, live output, `exit` closes the app.
- New terminal screen with colors, extra keys and command history.
- `dl save`, `dl undo`, `dl list` for `~/workspace`.
- Fixed backslashes inside double quotes.

## 0.4.1
- Type directly in the terminal; two rows of extra keys; shorter prompt.
- nanico text editor built in.
- Line history with up/down; clearer messages.

## 0.4.2
- CTRL and ALT light up while active; ALT key added.
- Clearer arrow symbols.
