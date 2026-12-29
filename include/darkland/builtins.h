#ifndef DARKLAND_BUILTINS_H
#define DARKLAND_BUILTINS_H
#include <stdbool.h>
#include <stdio.h>
#include "darkland/parser.h"
#include "darkland/shell.h"
int dl_builtin_execute(dl_shell_t *shell, const dl_command_t *command, FILE *output, bool *handled);
#endif
