#include "darkland/shell.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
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

static char history_path[DL_MAX_LINE_LENGTH + 32U];

static void remember(const char *line) {
    if (line[0] == '\0' || strlen(line) >= sizeof(history[0])) return;
    if (history_count > 0 && strcmp(history[history_count - 1], line) == 0) return;
    if (history_count == HISTORY) { (void)memmove(history, history + 1, sizeof(history[0]) * (HISTORY - 1)); --history_count; }
    (void)strcpy(history[history_count++], line);
}
static void load_history(const dl_shell_t *shell) {
    if (shell->home[0] == '\0') return;
    (void)snprintf(history_path, sizeof(history_path), "%s/.darkland", shell->home);
    (void)mkdir(history_path, 0700);
    (void)strcat(history_path, "/history");
    FILE *file = fopen(history_path, "r");
    if (file == NULL) return;
    char line[512];
    while (fgets(line, sizeof(line), file) != NULL) { line[strcspn(line, "\n")] = '\0'; remember(line); }
    (void)fclose(file);
}
static void save_history(void) {
    FILE *file = history_path[0] != '\0' ? fopen(history_path, "w") : NULL;
    if (file == NULL) return;
    (void)chmod(history_path, 0600);
    for (int i = 0; i < history_count; ++i) (void)fprintf(file, "%s\n", history[i]);
    (void)fclose(file);
}

typedef struct { char common[256]; int count; int directory; int print; } matches_t;

static void consider(matches_t *m, const char *name, int directory) {
    if (m->print) { (void)printf("%s%s  ", name, directory ? "/" : ""); return; }
    if (m->count++ == 0) { (void)snprintf(m->common, sizeof(m->common), "%s", name); m->directory = directory; return; }
    size_t i = 0U;
    while (m->common[i] != '\0' && m->common[i] == name[i]) ++i;
    if (m->common[i] != '\0' || name[i] != '\0') m->count = m->count < 2 ? 2 : m->count;
    else --m->count; /* same command in two PATH directories */
    m->common[i] = '\0';
}
static void scan(matches_t *m, const char *directory, const char *prefix, int programs) {
    DIR *dir = opendir(directory);
    if (dir == NULL) return;
    const struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, prefix, strlen(prefix)) != 0 || strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (entry->d_name[0] == '.' && prefix[0] != '.') continue;
        char path[DL_MAX_LINE_LENGTH + 300U];
        (void)snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
        struct stat info;
        const int is_dir = stat(path, &info) == 0 && S_ISDIR(info.st_mode);
        if (!programs || (!is_dir && access(path, X_OK) == 0)) consider(m, entry->d_name, is_dir);
    }
    (void)closedir(dir);
}
static void search(matches_t *m, const char *directory, const char *prefix, int command) {
    if (!command) { scan(m, directory, prefix, 0); return; }
    static const char *const builtins[] = {"cd", "clear", "dl", "echo", "exit", "export", "help", "jobs",
                                           "kill", "nanico", "pwd", "unset", "version", "wait"};
    for (size_t i = 0U; i < sizeof(builtins) / sizeof(builtins[0]); ++i)
        if (strncmp(builtins[i], prefix, strlen(prefix)) == 0) consider(m, builtins[i], 0);
    const char *path = getenv("PATH");
    char copy[DL_MAX_LINE_LENGTH];
    (void)snprintf(copy, sizeof(copy), "%s", path != NULL ? path : "");
    for (char *d = strtok(copy, ":"); d != NULL; d = strtok(NULL, ":")) scan(m, d, prefix, 1);
}
/* Tab: completes a command name or a path; lists the options when ambiguous. */
static void complete(char *line, size_t *length, size_t size) {
    size_t start = *length;
    while (start > 0U && strchr(" ;|&<>", line[start - 1U]) == NULL) --start;
    size_t before = start;
    while (before > 0U && line[before - 1U] == ' ') --before;
    const char *word = line + start, *slash = strrchr(word, '/');
    const int command = slash == NULL && (before == 0U || strchr(";|&", line[before - 1U]) != NULL);
    char directory[DL_MAX_LINE_LENGTH] = ".";
    const char *prefix = slash != NULL ? slash + 1 : word;
    if (slash != NULL) {
        const char *home = getenv("HOME");
        if (word[0] == '~' && word[1] == '/' && home != NULL)
            (void)snprintf(directory, sizeof(directory), "%s%.*s", home, (int)(slash - word), word + 1);
        else (void)snprintf(directory, sizeof(directory), "%.*s", (int)(slash - word + 1), word);
    }
    matches_t m = {0};
    search(&m, directory, prefix, command);
    if (m.count == 0) return;
    const size_t typed = strlen(prefix);
    for (const char *c = m.common + typed; *c != '\0' && *length + 3U < size; ++c) {
        if (strchr(" ;|&<>*?$'\"\\", *c) != NULL) { line[(*length)++] = '\\'; (void)putchar('\\'); }
        line[(*length)++] = *c;
        (void)putchar(*c);
    }
    if (m.count == 1 && *length + 2U < size) {
        line[(*length)++] = m.directory ? '/' : ' ';
        (void)putchar(line[*length - 1U]);
    }
    line[*length] = '\0';
    if (m.count > 1 && strlen(m.common) == typed) {
        (void)putchar('\n');
        m.print = 1;
        search(&m, directory, prefix, command);
        (void)printf("\n> %s", line);
    }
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
        else if (c == 9) complete(line, &length, size);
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
    if (result == 0) { remember(line); save_history(); }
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
        load_history(shell);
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
