# Architecture

The runtime is split into an Android text-console Activity, JNI bridge, C17 shell core, lexer/parser, built-in dispatcher, process executor and platform APIs.

The Activity submits commands through a single-thread executor. JNI serializes access to the native shell session and captures foreground output. The standalone CLI uses the same core through src/main.c.

The parser supports whitespace, single/double quotes, escaping, semicolon-separated commands and an ampersand background marker. It enforces limits before execution. No command substitution, expansion, globbing, pipes or redirection is performed. Parsed argv arrays are passed directly to execvp.

Foreground external commands use fork/execvp/waitpid. Background jobs are tracked in a bounded in-memory table and reaped with waitpid(WNOHANG). The APK is not a Linux container: executables and filesystem paths remain limited by Android sandboxing and SELinux.
