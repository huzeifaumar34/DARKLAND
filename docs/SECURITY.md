# Security model and known limitations

- No root request is made by default.
- Normal execution uses the Android application's UID and permissions.
- User input is parsed into argv arrays; it is not passed to sh -c.
- Input line, token, token count, command count and argument count are bounded.
- kill parses PID strictly and rejects values at or below 1.
- The APK requests no broad storage or network permissions in this milestone.
- JNI serializes shell access to protect session state.

External programs inherit the Android sandbox, SELinux domain, UID and environment. Android restricts executable files and filesystem paths.

Known limitations: job table is in-memory and limited to 32 entries; background output is not attached to the Android text console; kill sends SIGTERM only; no root bridge, plugin loader, script engine or Linux root filesystem is included; a foreground command that blocks indefinitely occupies the shell worker until it exits.

Do not include secrets, signing keys or personal data in public bug reports. Report reproducible security issues privately where possible.

The app targets SDK 28 so it can execute programs stored in its own data directory. This gives up the Android 10+ protection against running downloaded code, and the APK cannot be published on Google Play.
