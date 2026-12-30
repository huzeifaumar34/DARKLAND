#ifndef DARKLAND_SHELL_H
#define DARKLAND_SHELL_H
#include <stdbool.h>
#include <stdio.h>
#include <sys/types.h>
#include "darkland/common.h"
#include "darkland/parser.h"
typedef struct { int id; pid_t pid; bool active; int status; char command[DL_MAX_JOB_COMMAND]; } dl_job_t;
typedef struct {
    bool should_exit;
    int exit_status;
    int last_status;
    int next_job_id;
    char home[DL_MAX_LINE_LENGTH];
    char previous_directory[DL_MAX_LINE_LENGTH];
    dl_job_t jobs[DL_MAX_JOBS];
    const char *startup; /* Line run before the first prompt of an interactive shell, or NULL. */
} dl_shell_t;
int dl_shell_init(dl_shell_t *shell, const char *home_directory);
void dl_shell_destroy(dl_shell_t *shell);
int dl_repl(dl_shell_t *shell);
int dl_undo_command(dl_shell_t *shell, const dl_command_t *command, FILE *output);
int dl_shell_execute(dl_shell_t *shell, const char *line, FILE *output);
void dl_shell_reap_jobs(dl_shell_t *shell, FILE *output, bool announce);
int dl_shell_wait_jobs(dl_shell_t *shell, FILE *output);
bool dl_is_builtin_name(const char *name);
int dl_undo_protect(dl_shell_t *shell, const dl_command_t *command, FILE *output);
#endif
