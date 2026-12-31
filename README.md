# DARKLAND

Advanced Android Command-Line Environment

Version 0.10.0 · Early development · Phases 1–3

**[Download the latest APK](https://github.com/huzeifaumar34/DARKLAND/releases/latest/download/DARKLAND.apk)**

DARKLAND is an independent C17 command-line environment for Android. It does not require Termux. This milestone includes a modular shell engine, a text-only Android terminal surface, command parsing and process management. A graphical dashboard is intentionally deferred.

DARKLAND is not a Linux distribution and does not ship a complete userspace. External commands are resolved through the Android process PATH and remain subject to Android application sandboxing and SELinux policy.

## Vision

**Break things freely, go back with one command.**

DARKLAND aims to be a Linux-like command-line environment for Android, inspired by Termux, with **Undo** (environment snapshots) as its signature feature. CLI only for now, in English.

    dl save [name]          snapshot ~/workspace
    dl list                 numbered, dated snapshots
    dl diff [name|number]   preview what a restore would change
    dl undo [name|number]   restore (the current state is backed up first)

An automatic snapshot is taken before `rm`, `mv` or `>` touches the workspace. Scripts and other programs that delete files are not covered. The 20 newest automatic snapshots are kept; snapshots made with `dl save` are never removed.

Undo only restores files. It cannot reverse what already left the app, such as data sent over the network.

## Current capabilities

- C17 shell core and CMake build.
- Lexer/parser with single and double quotes, escapes, semicolon command sequences and background marker.
- Pipes (`|`) and redirection (`<`, `>`, `>>`).
- Undo snapshots with diff.
- `&&`, `||`, variables (`$VAR`, `${VAR}`, `$?`, `export`, `unset`), `~`, wildcards (`*`, `?`).
- Persistent history and Tab completion.
- Built-ins: help, version, pwd, cd, echo, jobs, wait, kill, clear and exit.
- External commands via fork(), execvp() and waitpid().
- Background jobs and job-status reaping.
- Android APK with minimal text-console Activity, not a graphical dashboard.
- Android CLI builds for arm64-v8a and armeabi-v7a through GitHub Actions.
- Native tests and CI sanitizer checks.

## Build and test on Linux

Requirements: C17 compiler, CMake 3.22.1+ and a POSIX-compatible environment.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    ./build/darkland-cli

Example:

    printf 'version\necho "hello from DARKLAND"\npwd\nexit 0\n' | ./build/darkland-cli

## Android APK

GitHub Actions installs Android SDK, NDK and CMake, then runs:

    gradle --no-daemon :app:assembleDebug

The debug APK is uploaded as the DARKLAND-debug-APK workflow artifact. The app targets API 28 (so it can run installed binaries) and supports API 23+.

## Standalone Android CLI

The workflow cross-compiles CLI executables for arm64-v8a and armeabi-v7a. Artifacts are named DARKLAND-CLI-<abi>; they are not APKs. The APK is the normal Android installation path.

## Syntax supported in 0.10.0

    help
    version
    pwd
    cd /some/path
    echo "one command"; pwd
    sleep 5 &
    jobs
    wait
    kill 12345
    exit 0

Limits: 4096 bytes per input line, 1024 bytes per token, 256 arguments per command, 512 tokens and 32 commands per line.

Numbered redirection (`2>`), background pipelines, variable expansion, globbing, scripting, aliases, persistent history and plugin loading are not included yet.

## Milestones

| Phase | Scope | Status |
|---|---|---|
| 1 | Foundation, CMake, C17 core, Android packaging and CI | Implemented |
| 2 | Lexer, parser, built-ins and command dispatch | Implemented |
| 3 | External processes, background jobs, signals and wait | Core support implemented |
| 4 | History, environment expansion and aliases | Planned |
| 5 | Pipes, redirection, completion and scripting | Planned |
| 6 | Plugin API, security hardening and optional root bridge | Planned |
| 7 | Expanded Android packaging | Planned |
| 8 | Customizable GUI and visual terminal | Planned |

## Security model

DARKLAND runs with the Android app's normal UID and permissions. Root is not requested or assumed. External programs are invoked directly through argv; user input is not passed to /system/bin/sh -c. See docs/SECURITY.md.

## License

MIT. See LICENSE.
