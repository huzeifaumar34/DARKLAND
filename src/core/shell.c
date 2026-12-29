#include "darkland/shell.h"
#include "darkland/builtins.h"
#include "darkland/process.h"
#include <errno.h>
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
    dl_process_reap(shell, NULL, false); /* running jobs keep running, as in other shells */
    memset(shell, 0, sizeof(*shell));
}

void dl_shell_reap_jobs(dl_shell_t *shell, FILE *output, bool announce) {
    dl_process_reap(shell, output, announce);
}

int dl_shell_wait_jobs(dl_shell_t *shell, FILE *output) {
    return dl_process_wait_all(shell, output);
}

bool dl_is_builtin_name(const char *name) {
    static const char *const names[] = {
        "help", "version", "pwd", "cd", "echo", "jobs", "wait", "kill", "clear", "exit", "dl", "export", "unset"
    };
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i)
        if (strcmp(name, names[i]) == 0) return true;
    return false;
}

static int run_segment(dl_shell_t *shell, const char *line, FILE *output) {
    dl_parse_result_t parsed;
    char error[256];
    if (dl_parse_expand(line, &parsed, shell->last_status, error, sizeof(error)) != 0) {
        (void)fprintf(output, "darkland: parse error: %s\n", error);
        return shell->last_status = 2;
    }
    int status = 0;
    for (size_t i = 0U; i < parsed.count && !shell->should_exit; ++i) {
        bool handled = false;
        const dl_command_t *command = &parsed.commands[i];
        size_t count = 1U;
        while (parsed.commands[i + count - 1U].pipe) ++count;
        int blocked = 0;
        for (size_t k = 0U; k < count && blocked == 0; ++k) blocked = dl_undo_protect(shell, &command[k], output);
        if (blocked != 0) status = 1;
        else if (count > 1U) {
            if (command[count - 1U].background) {
                (void)fputs("darkland: pipelines cannot run in the background yet\n", output);
                status = 2;
            } else status = dl_process_pipeline(shell, command, count, output);
        } else if (command->background && dl_is_builtin_name(command->argv[0])) {
            (void)fprintf(output, "darkland: %s: built-ins cannot run in the background\n", command->argv[0]);
            status = 2;
        } else if (!dl_is_builtin_name(command->argv[0]) && strchr(command->argv[0], '=') == NULL) {
            status = dl_process_execute(shell, command, output);
        } else {
            FILE *target = output;
            const char *failed = NULL;
            if (command->in != NULL) {
                const int fd = dl_redirect_open(command, 1);
                if (fd < 0) failed = command->in; else (void)close(fd);
            }
            if (failed == NULL && command->out != NULL) {
                const int fd = dl_redirect_open(command, 0);
                target = fd < 0 ? NULL : fdopen(fd, command->append ? "a" : "w");
                if (target == NULL) { if (fd >= 0) (void)close(fd); failed = command->out; }
            }
            if (failed != NULL) { (void)fprintf(output, "darkland: %s: %s\n", failed, strerror(errno)); status = 1; }
            else {
                status = dl_builtin_execute(shell, command, target, &handled);
                if (target != output) (void)fclose(target);
            }
        }
        i += count - 1U;
        shell->last_status = status;
    }
    dl_parse_result_destroy(&parsed);
    (void)fflush(output);
    return shell->should_exit ? shell->exit_status : status;
}

/* Splits at top-level ; & && || so that each part is expanded right before it runs. */
int dl_shell_execute(dl_shell_t *shell, const char *line, FILE *output) {
    if (shell == NULL || line == NULL || output == NULL) return 1;
    dl_shell_reap_jobs(shell, output, true);
    dl_parse_result_t check;
    char error[256];
    if (dl_parse_line(line, &check, error, sizeof(error)) != 0) {
        (void)fprintf(output, "darkland: parse error: %s\n", error);
        return shell->last_status = 2;
    }
    dl_parse_result_destroy(&check);
    const size_t length = strlen(line);
    char part[DL_MAX_LINE_LENGTH + 1U];
    char quote = '\0', previous = ';';
    size_t start = 0U;
    for (size_t i = 0U; i <= length && !shell->should_exit; ++i) {
        const char c = line[i];
        if (c == '\\' && quote != '\'' && i + 1U < length) { ++i; continue; }
        if (quote != '\0') { if (c == quote) quote = '\0'; continue; }
        if (c == '\'' || c == '"') { quote = c; continue; }
        char op = '\0';
        size_t width = 1U;
        if (c == '\0' || c == ';') op = ';';
        else if (c == '&') { if (line[i + 1U] == '&') { op = 'a'; width = 2U; } else op = '&'; }
        else if (c == '|' && line[i + 1U] == '|') { op = 'o'; width = 2U; }
        if (op == '\0') continue;
        const size_t end = i + (op == '&' ? 1U : 0U);
        memcpy(part, line + start, end - start);
        part[end - start] = '\0';
        const bool skip = (previous == 'a' && shell->last_status != 0) || (previous == 'o' && shell->last_status == 0);
        if (op == '&' && (previous == 'a' || previous == 'o')) {
            (void)fputs("darkland: && / || lists cannot run in the background yet\n", output);
            shell->last_status = 2;
        } else if (!skip && end > start) (void)run_segment(shell, part, output);
        previous = op;
        i += width - 1U;
        start = i + 1U;
    }
    (void)fflush(output);
    return shell->should_exit ? shell->exit_status : shell->last_status;
}
