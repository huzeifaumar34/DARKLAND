#include "darkland/shell.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define HISTORY 50
static char history[HISTORY][512];
static int history_count;

static void erase_last(char *line, size_t *length) {
    if (*length == 0U) return;
    do { --*length; } while (*length > 0U && ((unsigned char)line[*length] & 0xC0U) == 0x80U);
    line[*length] = '\0';
    (void)fputs("\b \b", stdout);
}

/* Small line editor: backspace, history with up/down, ^C, ^D. -1 means EOF. */
static int read_line(char *line, size_t size) {
    struct termios saved, raw;
    if (tcgetattr(STDIN_FILENO, &saved) != 0) return -1;
    raw = saved;
    raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
    size_t length = 0U;
    int position = history_count, result = 0;
    line[0] = '\0';
    for (;;) {
        (void)fflush(stdout);
        unsigned char c;
        if (read(STDIN_FILENO, &c, 1) != 1) { result = -1; break; }
        if (c == '\r' || c == '\n') break;
        if (c == 4 && length == 0U) { result = -1; break; }
        if (c == 3) { (void)fputs("^C", stdout); line[0] = '\0'; break; }
        if (c == 127 || c == 8) erase_last(line, &length);
        else if (c == 27) {
            unsigned char k = 0;
            if (read(STDIN_FILENO, &k, 1) != 1 || k != '[') continue;
            while (read(STDIN_FILENO, &k, 1) == 1 && (k < '@' || k > '~')) {}
            if (k == 'A' && position > 0) --position;
            else if (k == 'B' && position < history_count) ++position;
            else continue;
            while (length > 0U) erase_last(line, &length);
            if (position < history_count) {
                (void)snprintf(line, size, "%s", history[position]);
                length = strlen(line);
                (void)fputs(line, stdout);
            }
        } else if (c >= 32 && length + 1U < size) {
            line[length++] = (char)c;
            line[length] = '\0';
            (void)putchar(c);
        }
    }
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &saved);
    (void)putchar('\n');
    if (result == 0 && line[0] != '\0' && strlen(line) < sizeof(history[0])) {
        if (history_count == HISTORY) { (void)memmove(history, history + 1, sizeof(history[0]) * (HISTORY - 1)); --history_count; }
        (void)strcpy(history[history_count++], line);
    }
    return result;
}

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
        if (interactive) {
            prompt(shell);
            if (read_line(line, sizeof(line)) != 0) break;
            status = dl_shell_execute(shell, line, stdout);
            continue;
        }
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
