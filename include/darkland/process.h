#ifndef DARKLAND_PROCESS_H
#define DARKLAND_PROCESS_H
#include <stdio.h>
#include "darkland/parser.h"
#include "darkland/shell.h"
int dl_process_execute(dl_shell_t *shell, const dl_command_t *command, FILE *output);
void dl_process_reap(dl_shell_t *shell, FILE *output, bool announce);
int dl_process_wait_all(dl_shell_t *shell, FILE *output);
int dl_process_pipeline(dl_shell_t *shell, const dl_command_t *commands, size_t count, FILE *output);
int dl_redirect_open(const dl_command_t *command, int input);
#endif
