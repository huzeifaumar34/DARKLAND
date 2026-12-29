# Command reference — 0.3.0

| Command | Usage | Description |
|---|---|---|
| help | help | Show commands and syntax |
| version | version | Show version |
| pwd | pwd | Print current directory |
| cd | cd [directory] | Change directory; no argument selects HOME; cd - returns to the previous directory |
| echo | echo [text...] | Print arguments |
| jobs | jobs | List background jobs |
| wait | wait | Wait for active background jobs |
| kill | kill PID | Send SIGTERM to a PID greater than 1 |
| clear | clear | Emit terminal clear/home sequences |
| exit | exit [0..255] | Exit the shell |

External programs are resolved through execvp and PATH. Android commonly provides some tools through /system/bin, but DARKLAND does not bundle GNU/Linux userland.

Pipes, redirection, environment expansion, globbing, command substitution, aliases, history and scripts are not supported in 0.3.0.

## 0.5.0

`a | b`, `< file`, `> file`, `>> file`

`dl save [name]`, `dl list`, `dl diff [name|number]`, `dl undo [name|number]`
