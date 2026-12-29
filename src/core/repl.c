#include "darkland/shell.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

static void prompt(const dl_shell_t *shell) {
    char cwd[DL_MAX_LINE_LENGTH];
    if (getcwd(cwd, sizeof(cwd)) == NULL) (void)strcpy(cwd, "?");
    const size_t home = strlen(shell->home);
    const int tilde = home > 1U && strncmp(cwd, shell->home, home) == 0 && (cwd[home] == '/' || cwd[home] == '\0');
    (void)printf("\033[34m%s%s\033[0m \033[%dm>\033[0m ", tilde ? "~" : "", tilde ? cwd + home : cwd,
                 shell->last_status == 0 ? 32 : 31);
    (void)fflush(stdout);
}

int dl_repl(dl_shell_t *shell) {
    const int interactive = isatty(STDIN_FILENO);
    if (interactive) {
        (void)signal(SIGINT, SIG_IGN);
        (void)signal(SIGQUIT, SIG_IGN);
        (void)signal(SIGTSTP, SIG_IGN);
        (void)printf("DARKLAND %s\nType 'help' for commands.\n", DL_VERSION);
    }
    char line[DL_MAX_LINE_LENGTH + 2U];
    int status = 0;
    while (!shell->should_exit) {
        if (interactive) prompt(shell);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            if (ferror(stdin) && errno == EINTR) { clearerr(stdin); continue; }
            break;
        }
        size_t length = strlen(line);
        if (length > 0U && line[length - 1U] == '\n') line[--length] = '\0';
        else if (!feof(stdin)) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {}
            (void)fputs("darkland: input line too long\n", stdout);
            status = 2;
            continue;
        }
        status = dl_shell_execute(shell, line, stdout);
    }
    return shell->should_exit ? shell->exit_status : status;
}
