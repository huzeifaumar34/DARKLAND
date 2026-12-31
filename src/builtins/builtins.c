#include "darkland/builtins.h"
#include "darkland/process.h"
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static bool is_assignment(const char *word) {
    const char *c = word;
    if (*c >= '0' && *c <= '9') return false;
    while (*c == '_' || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9')) ++c;
    return c != word && *c == '=';
}
static int builtin_help(FILE *output) {
    (void)fputs("DARKLAND " DL_VERSION "\n"
        "cd pwd echo clear exit version help\n"
        "jobs wait kill     background jobs (&)\n"
        "nanico FILE        text editor (^G help)\n"
        "cmd | cmd  < >  >> pipes and redirection\n"
        "&& ||  $VAR  * ?   lists, variables, wildcards\n"
        "export unset       environment variables\n"
        "dl save [name]     snapshot ~/workspace\n"
        "dl diff [name|n]   preview a restore\n"
        "dl undo [name]     restore it\n"
        "dl list            list snapshots\n", output);
    return 0;
}
static int builtin_cd(dl_shell_t *shell, const dl_command_t *command, FILE *output) {
    if (command->argc > 2) { (void)fprintf(output, "darkland: cd: expected zero or one argument\n"); return 2; }
    char target[DL_MAX_LINE_LENGTH];
    if (command->argc == 1) {
        if (shell->home[0] == '\0') { (void)fprintf(output, "darkland: cd: HOME is not set\n"); return 1; }
        (void)snprintf(target, sizeof(target), "%s", shell->home);
    } else if (strcmp(command->argv[1], "-") == 0) {
        if (shell->previous_directory[0] == '\0') { (void)fprintf(output, "darkland: cd: previous directory is not set\n"); return 1; }
        (void)snprintf(target, sizeof(target), "%s", shell->previous_directory);
    } else {
        if (strlen(command->argv[1]) >= sizeof(target)) { (void)fprintf(output, "darkland: cd: path is too long\n"); return 1; }
        (void)snprintf(target, sizeof(target), "%s", command->argv[1]);
    }
    char old_directory[DL_MAX_LINE_LENGTH];
    if (getcwd(old_directory, sizeof(old_directory)) == NULL) old_directory[0] = '\0';
    if (chdir(target) != 0) { (void)fprintf(output, "darkland: cd: %s: %s\n", target, strerror(errno)); return 1; }
    if (old_directory[0] != '\0') (void)snprintf(shell->previous_directory, sizeof(shell->previous_directory), "%s", old_directory);
    return 0;
}
static int builtin_jobs(dl_shell_t *shell, FILE *output) {
    dl_process_reap(shell, output, false);
    bool found = false;
    for (size_t i = 0U; i < DL_MAX_JOBS; ++i) {
        const dl_job_t *job = &shell->jobs[i];
        if (job->pid == 0) continue;
        found = true;
        (void)fprintf(output, "[%d] %s %ld %s\n", job->id, job->active ? "running" : "done", (long)job->pid, job->command);
    }
    if (!found) (void)fprintf(output, "no background jobs\n");
    return 0;
}
static int builtin_kill(const dl_command_t *command, FILE *output) {
    if (command->argc != 2) { (void)fprintf(output, "usage: kill PID\n"); return 2; }
    errno = 0; char *end = NULL;
    const long parsed = strtol(command->argv[1], &end, 10);
    if (errno != 0 || end == command->argv[1] || *end != '\0' || parsed <= 1L || parsed > (long)INT_MAX) {
        (void)fprintf(output, "darkland: kill: invalid PID\n"); return 2;
    }
    if (kill((pid_t)parsed, SIGTERM) != 0) { (void)fprintf(output, "darkland: kill: %ld: %s\n", parsed, strerror(errno)); return 1; }
    return 0;
}
static int parse_exit_status(const char *text, int *status) {
    errno = 0; char *end = NULL;
    const long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 0L || value > 255L) return -1;
    *status = (int)value; return 0;
}
int dl_builtin_execute(dl_shell_t *shell, const dl_command_t *command, FILE *output, bool *handled) {
    if (shell == NULL || command == NULL || output == NULL || handled == NULL || command->argc == 0) return 1;
    *handled = true; const char *name = command->argv[0];
    if (strcmp(name, "help") == 0) {
        if (command->argc != 1) { (void)fprintf(output, "usage: help\n"); return 2; }
        return builtin_help(output);
    }
    if (strcmp(name, "version") == 0) { (void)fprintf(output, "DARKLAND %s (C17 core)\n", DL_VERSION); return 0; }
    if (strcmp(name, "pwd") == 0) {
        char directory[DL_MAX_LINE_LENGTH];
        if (getcwd(directory, sizeof(directory)) == NULL) { (void)fprintf(output, "darkland: pwd: %s\n", strerror(errno)); return 1; }
        (void)fprintf(output, "%s\n", directory); return 0;
    }
    if (strcmp(name, "dl") == 0) return dl_undo_command(shell, command, output);
    if (strcmp(name, "cd") == 0) return builtin_cd(shell, command, output);
    if (strcmp(name, "echo") == 0) {
        for (int i = 1; i < command->argc; ++i) { if (i > 1) (void)fputc(' ', output); (void)fputs(command->argv[i], output); }
        (void)fputc('\n', output); return 0;
    }
    if (strcmp(name, "jobs") == 0) {
        if (command->argc != 1) { (void)fprintf(output, "usage: jobs\n"); return 2; }
        return builtin_jobs(shell, output);
    }
    if (strcmp(name, "wait") == 0) {
        if (command->argc != 1) { (void)fprintf(output, "usage: wait\n"); return 2; }
        return dl_process_wait_all(shell, output);
    }
    if (strcmp(name, "kill") == 0) return builtin_kill(command, output);
    if (strcmp(name, "clear") == 0) {
        if (command->argc != 1) { (void)fprintf(output, "usage: clear\n"); return 2; }
        (void)fputs("\033[H\033[2J\033[3J", output); return 0;
    }
    if (strcmp(name, "exit") == 0) {
        if (command->argc > 2) { (void)fprintf(output, "usage: exit [status]\n"); return 2; }
        int status = shell->last_status;
        if (command->argc == 2 && parse_exit_status(command->argv[1], &status) != 0) {
            (void)fprintf(output, "darkland: exit: status must be between 0 and 255\n"); return 2;
        }
        shell->should_exit = true; shell->exit_status = status; return status;
    }
    if (strcmp(name, "export") == 0 || strcmp(name, "unset") == 0 || is_assignment(name)) {
        const bool unset = strcmp(name, "unset") == 0;
        const int first = is_assignment(name) ? 0 : 1;
        for (int i = first; i < command->argc; ++i) {
            char key[128];
            const char *equals = strchr(command->argv[i], '=');
            const size_t length = equals != NULL ? (size_t)(equals - command->argv[i]) : strlen(command->argv[i]);
            if (length == 0U || length >= sizeof(key)) { (void)fputs("darkland: invalid variable name\n", output); return 2; }
            memcpy(key, command->argv[i], length);
            key[length] = '\0';
            if (unset) (void)unsetenv(key);
            else if (equals != NULL && setenv(key, equals + 1, 1) != 0) return 1;
        }
        return 0;
    }
    *handled = false; return 0;
}
