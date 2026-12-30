#include "darkland/shell.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define HISTORY 50
static char history[HISTORY][512];
static int history_count;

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
static int complete(char *line, size_t *length, size_t size) {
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
    if (m.count == 0) return 0;
    const size_t typed = strlen(prefix);
    for (const char *c = m.common + typed; *c != '\0' && *length + 3U < size; ++c) {
        if (strchr(" ;|&<>*?$'\"\\", *c) != NULL) line[(*length)++] = '\\';
        line[(*length)++] = *c;
    }
    if (m.count == 1 && *length + 2U < size) {
        line[(*length)++] = m.directory ? '/' : ' ';
    }
    line[*length] = '\0';
    if (m.count > 1 && strlen(m.common) == typed) {
        (void)putchar('\n');
        m.print = 1;
        search(&m, directory, prefix, command);
        (void)putchar('\n');
        return 1;
    }
    return 0;
}

static int is_continuation(char c) { return ((unsigned char)c & 0xC0U) == 0x80U; }

static size_t previous_char(const char *line, size_t at) {
    if (at == 0U) return 0U;
    do { --at; } while (at > 0U && is_continuation(line[at]));
    return at;
}

static size_t next_char(const char *line, size_t at, size_t length) {
    if (at >= length) return length;
    do { ++at; } while (at < length && is_continuation(line[at]));
    return at;
}

/* Screen columns used by line[0..end): one per UTF-8 character. */
static size_t columns_of(const char *line, size_t end) {
    size_t count = 0U;
    for (size_t i = 0U; i < end; ++i) if (!is_continuation(line[i])) ++count;
    return count;
}

static size_t screen_columns(void) {
    struct winsize window;
    return ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) == 0 && window.ws_col > 0 ? window.ws_col : 80U;
}

/* Builds the colored prompt and returns how many columns it takes. */
static size_t build_prompt(const dl_shell_t *shell, char *text, size_t size) {
    char cwd[DL_MAX_LINE_LENGTH];
    if (getcwd(cwd, sizeof(cwd)) == NULL) (void)strcpy(cwd, "?");
    const size_t home = strlen(shell->home);
    const int tilde = home > 1U && strncmp(cwd, shell->home, home) == 0 && (cwd[home] == '/' || cwd[home] == '\0');
    const char *path = tilde ? cwd + home : cwd;
    (void)snprintf(text, size, "\033[34m%s%s\033[0m \033[%dm>\033[0m ", tilde ? "~" : "", path,
                   shell->last_status == 0 ? 32 : 31);
    return (tilde ? 1U : 0U) + columns_of(path, strlen(path)) + 3U;
}

/* Redraws prompt and line, also when they wrap, and places the cursor. */
static void redraw(const char *prompt, size_t prompt_width, const char *line, size_t length,
                   size_t cursor, size_t *cursor_row) {
    const size_t columns = screen_columns();
    if (*cursor_row > 0U) (void)printf("\033[%zuA", *cursor_row);
    (void)printf("\r\033[J%s%s", prompt, line);
    const size_t end = prompt_width + columns_of(line, length);
    const size_t target = prompt_width + columns_of(line, cursor);
    if (end % columns == 0U) (void)fputs("\r\n", stdout);
    const size_t end_row = end / columns;
    *cursor_row = target / columns;
    if (end_row > *cursor_row) (void)printf("\033[%zuA", end_row - *cursor_row);
    (void)fputs("\r", stdout);
    if (target % columns > 0U) (void)printf("\033[%zuC", target % columns);
}

static int read_byte(unsigned char *c) {
    ssize_t count;
    do { count = read(STDIN_FILENO, c, 1); } while (count < 0 && errno == EINTR);
    return count == 1;
}

/* Small line editor: arrows, Home/End, Delete, Backspace, Tab, history, ^A ^E ^C ^D. -1 means EOF. */
static int read_line(const dl_shell_t *shell, char *line, size_t size) {
    struct termios saved, raw;
    if (tcgetattr(STDIN_FILENO, &saved) != 0) return -1;
    raw = saved;
    raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
    char prompt[DL_MAX_LINE_LENGTH + 64U];
    const size_t prompt_width = build_prompt(shell, prompt, sizeof(prompt));
    size_t length = 0U, cursor = 0U, cursor_row = 0U;
    int position = history_count, result = 0;
    line[0] = '\0';
    redraw(prompt, prompt_width, line, length, cursor, &cursor_row);
    for (;;) {
        (void)fflush(stdout);
        unsigned char c;
        if (!read_byte(&c)) { result = -1; break; }
        if (c == '\r' || c == '\n') break;
        if (c == 4 && length == 0U) { result = -1; break; }
        if (c == 3) {
            redraw(prompt, prompt_width, line, length, length, &cursor_row);
            (void)fputs("^C", stdout);
            line[0] = '\0';
            length = cursor = 0U;
            break;
        }
        if (c == 9) {
            /* Complete the text before the cursor, keeping what comes after it. */
            char tail[DL_MAX_LINE_LENGTH + 2U];
            const size_t tail_length = length - cursor;
            (void)memcpy(tail, line + cursor, tail_length + 1U);
            size_t head = cursor;
            line[head] = '\0';
            const size_t old_head = head;
            (void)putchar('\r');
            if (cursor_row > 0U) (void)printf("\033[%zuA", cursor_row);
            (void)fputs("\033[J", stdout);
            (void)printf("%s%s", prompt, line);
            cursor_row = 0U;
            (void)fflush(stdout);
            const int listed = complete(line, &head, size - tail_length);
            (void)memcpy(line + head, tail, tail_length + 1U);
            length = head + tail_length;
            cursor = head;
            /* Without a list, go back up to where the prompt starts before redrawing. */
            if (!listed) cursor_row = (prompt_width + columns_of(line, old_head)) / screen_columns();
        }
        else if (c == 1) cursor = 0U;
        else if (c == 5) cursor = length;
        else if (c == 127 || c == 8) {
            if (cursor == 0U) continue;
            const size_t start = previous_char(line, cursor);
            (void)memmove(line + start, line + cursor, length - cursor + 1U);
            length -= cursor - start;
            cursor = start;
        } else if (c == 27) {
            unsigned char k = 0;
            if (!read_byte(&k) || (k != '[' && k != 'O')) continue;
            int number = 0, first = 1;
            while (read_byte(&k) && (k < '@' || k > '~')) {
                if (k == ';') first = 0;
                else if (first && k >= '0' && k <= '9' && number < 100) number = number * 10 + (k - '0');
            }
            if (k == 'D') cursor = previous_char(line, cursor);
            else if (k == 'C') cursor = next_char(line, cursor, length);
            else if (k == 'H' || (k == '~' && (number == 1 || number == 7))) cursor = 0U;
            else if (k == 'F' || (k == '~' && (number == 4 || number == 8))) cursor = length;
            else if (k == '~' && number == 3) {
                const size_t end = next_char(line, cursor, length);
                (void)memmove(line + cursor, line + end, length - end + 1U);
                length -= end - cursor;
            } else if ((k == 'A' && position > 0) || (k == 'B' && position < history_count)) {
                position += k == 'A' ? -1 : 1;
                (void)snprintf(line, size, "%s", position < history_count ? history[position] : "");
                length = cursor = strlen(line);
            } else continue;
        } else if (c >= 32) {
            /* Collect a whole UTF-8 character before drawing it. */
            char bytes[4] = {(char)c, 0, 0, 0};
            const size_t wanted = c >= 0xF0 ? 4U : c >= 0xE0 ? 3U : c >= 0xC0 ? 2U : 1U;
            size_t count = 1U;
            while (count < wanted && read_byte((unsigned char *)&bytes[count])) ++count;
            if (length + count >= size) continue;
            (void)memmove(line + cursor + count, line + cursor, length - cursor + 1U);
            (void)memcpy(line + cursor, bytes, count);
            length += count;
            cursor += count;
        } else continue;
        redraw(prompt, prompt_width, line, length, cursor, &cursor_row);
    }
    if (result == 0 && line[0] != '\0') redraw(prompt, prompt_width, line, length, length, &cursor_row);
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &saved);
    (void)putchar('\n');
    if (result == 0) { remember(line); save_history(); }
    return result;
}

int dl_repl(dl_shell_t *shell) {
    const int interactive = isatty(STDIN_FILENO);
    if (interactive) {
        (void)signal(SIGINT, SIG_IGN);
        (void)signal(SIGQUIT, SIG_IGN);
        (void)signal(SIGTSTP, SIG_IGN);
        load_history(shell);
        (void)printf("DARKLAND %s\nType 'help' for commands.\n", DL_VERSION);
        if (shell->startup != NULL) {
            (void)fflush(stdout);
            (void)dl_shell_execute(shell, shell->startup, stdout);
        }
    }
    char line[DL_MAX_LINE_LENGTH + 2U];
    int status = 0;
    while (!shell->should_exit) {
        if (interactive) {
            if (read_line(shell, line, sizeof(line)) != 0) break;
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
