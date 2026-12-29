#include "darkland/shell.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    dl_shell_t shell;
    if (dl_shell_init(&shell, NULL) != 0) {
        (void)fprintf(stderr, "darkland: failed to initialize shell\n");
        return 1;
    }
    const bool interactive = isatty(STDIN_FILENO) != 0;
    if (interactive) {
        struct sigaction ignore_interrupt;
        memset(&ignore_interrupt, 0, sizeof(ignore_interrupt));
        ignore_interrupt.sa_handler = SIG_IGN;
        (void)sigemptyset(&ignore_interrupt.sa_mask);
        (void)sigaction(SIGINT, &ignore_interrupt, NULL);
        (void)sigaction(SIGQUIT, &ignore_interrupt, NULL);
    }
    char line[DL_MAX_LINE_LENGTH + 2U];
    int status = 0;
    if (interactive) (void)printf("DARKLAND %s — C17 CLI\nType 'help' for commands.\n", DL_VERSION);

    while (!shell.should_exit) {
        if (interactive) { (void)fputs("darkland> ", stdout); (void)fflush(stdout); }
        if (fgets(line, sizeof(line), stdin) == NULL) {
            if (ferror(stdin) != 0 && errno == EINTR) { clearerr(stdin); continue; }
            break;
        }
        size_t length = strlen(line);
        const bool has_newline = length > 0U && line[length - 1U] == '\n';
        if (has_newline) line[--length] = '\0';
        if (length > DL_MAX_LINE_LENGTH ||
            (!has_newline && !feof(stdin) && length == DL_MAX_LINE_LENGTH + 1U)) {
            int character;
            while ((character = getchar()) != '\n' && character != EOF) { /* Drain overlong input. */ }
            (void)fprintf(stderr, "darkland: input line exceeds 4096 bytes\n");
            status = 2;
            continue;
        }
        status = dl_shell_execute(&shell, line, stdout);
    }
    (void)dl_shell_wait_jobs(&shell, stdout);
    if (feof(stdin) != 0 && interactive) (void)fputc('\n', stdout);
    const int final_status = shell.should_exit ? shell.exit_status : status;
    dl_shell_destroy(&shell);
    return final_status;
}
