# DARKLAND roadmap

Signature feature: **Undo**. CLI only, English only.

| Version | Scope |
|---|---|
| 0.3.0 | Shell core, built-ins, processes, background jobs, APK, CI |
| 0.4 | Fix `exit` in the app, PTY and Ctrl+C, large and binary output |
| 0.5 | Pipes, redirection, variables, history |
| 0.5.0 status (current) | Done: pipes, redirection, Undo history, diff, automatic snapshots. Pending: variables, persistent history |
| 0.6 | Undo v1: `dl save` / `dl undo` for a work folder |
| 0.7 | Packages (first settle how to run downloaded binaries on Android) |
| 0.8 | Undo for the whole environment |
| Later | `dl why`, `dl new`, `dl recipe` |

Features are complete only after tests and device validation.
