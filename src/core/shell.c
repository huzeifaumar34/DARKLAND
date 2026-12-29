#include "darkland/shell.h"
#include "darkland/builtins.h"
#include "darkland/process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int dl_shell_init(dl_shell_t *shell, const char *home_directory) {
    if (shell == NULL) return -1;
    memset(shell, 0, sizeof(*shell));
    shell->next_job_id = 1;
    if (home_directory != NULL && home_directory[0] != '\0') {
        if (strlen(home_directory) >= sizeof(shell->home)) return -1;
        (void)snprintf(shell->home, sizeof(shell->home), "%s", home_directory);
        (void)setenv("HOME", shell->home, 1);
    } else {
        const char *home = getenv("HOME");
        if (home != NULL && strlen(home) < sizeof(shell->home))
            (void)snprintf(shell->home, sizeof(shell->home), "%s", home);
    }
    if (getenv("PATH") == NULL) {
#if defined(__ANDROID__)
        (void)setenv("PATH", "/system/bin:/system/xbin", 1);
#else
        (void)setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
#endif
    }
    return 0;
}

void dl_shell_destroy(dl_shell_t *shell) {
    if (shell == NULL) return;
    (void)dl_process_wait_all(shell, NULL);
    memset(shell, 0, sizeof(*shell));
}

void dl_shell_reap_jobs(dl_shell_t *shell, FILE *output, bool announce) {
    dl_process_reap(shell, output, announce);
}

int dl_shell_wait_jobs(dl_shell_t *shell, FILE *output) {
    return dl_process_wait_all(shell, output);
}

static bool is_builtin_name(const char *name) {
    static const char *const names[] = {
        "help", "version", "pwd", "cd", "echo", "jobs", "wait", "kill", "clear", "exit", "dl"
    };
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i)
        if (strcmp(name, names[i]) == 0) return true;
    return false;
}

int dl_shell_execute(dl_shell_t *shell, const char *line, FILE *output) {
    if (shell == NULL || line == NULL || output == NULL) return 1;
    dl_shell_reap_jobs(shell, output, true);
    dl_parse_result_t parsed;
    char error[256];
    if (dl_parse_line(line, &parsed, error, sizeof(error)) != 0) {
        (void)fprintf(output, "darkland: parse error: %s\n", error);
        return 2;
    }
    int status = 0;
    for (size_t i = 0U; i < parsed.count && !shell->should_exit; ++i) {
        bool handled = false;
        const dl_command_t *command = &parsed.commands[i];
        if (command->background && is_builtin_name(command->argv[0])) {
            (void)fprintf(output, "darkland: %s: built-ins cannot run in the background\n", command->argv[0]);
            status = 2;
        } else {
            status = dl_builtin_execute(shell, command, output, &handled);
            if (!handled) status = dl_process_execute(shell, command, output);
        }
        shell->last_status = status;
    }
    dl_parse_result_destroy(&parsed);
    (void)fflush(output);
    return shell->should_exit ? shell->exit_status : status;
}
