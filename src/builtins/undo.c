#define _XOPEN_SOURCE 700
#include "darkland/shell.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH_SIZE (DL_MAX_LINE_LENGTH + 128U)

static int run(const char *program, const char *flag, const char *a, const char *b) {
    const pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        (void)signal(SIGINT, SIG_DFL);
        (void)execlp(program, program, flag, a, b, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

#define MAX_AUTOMATIC 20

typedef struct { char work[PATH_SIZE], data[PATH_SIZE], snaps[PATH_SIZE]; } paths_t;

static void join(char *out, const char *a, const char *b) {
    if (snprintf(out, PATH_SIZE, "%s/%s", a, b) >= (int)PATH_SIZE) out[0] = '\0';
}
static int prepare(const dl_shell_t *shell, paths_t *p) {
    if (shell->home[0] == '\0') return -1;
    join(p->work, shell->home, "workspace");
    join(p->data, shell->home, ".darkland");
    join(p->snaps, p->data, "snapshots");
    (void)mkdir(p->work, 0700); (void)mkdir(p->data, 0700); (void)mkdir(p->snaps, 0700);
    return 0;
}
/* Numbered entries are "<id>_<yyyymmdd-hhmmss>_<label>"; returns 0 for anything else. */
static long entry_id(const char *entry, const char **stamp, const char **label) {
    char *end = NULL;
    const long id = strtol(entry, &end, 10);
    if (id <= 0 || *end != '_' || strlen(end) < 18U || end[16] != '_') return 0;
    if (stamp != NULL) *stamp = end + 1;
    if (label != NULL) *label = end + 17;
    return id;
}
static int newest_first(const void *a, const void *b) {
    const long x = entry_id(*(char *const *)a, NULL, NULL), y = entry_id(*(char *const *)b, NULL, NULL);
    return (x < y) - (x > y);
}
static size_t load(const char *path, char ***names) {
    DIR *dir = opendir(path);
    size_t count = 0U;
    const struct dirent *entry;
    *names = NULL;
    while (dir != NULL && (entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char **grown = realloc(*names, (count + 1U) * sizeof(**names));
        if (grown == NULL) break;
        *names = grown;
        if ((grown[count] = strdup(entry->d_name)) != NULL) ++count;
    }
    if (dir != NULL) (void)closedir(dir);
    if (count > 1U) qsort(*names, count, sizeof(**names), newest_first);
    return count;
}
static void unload(char **names, size_t count) {
    for (size_t i = 0U; i < count; ++i) free(names[i]);
    free(names);
}
static int automatic(const char *label) { return strcmp(label, "auto") == 0 || strcmp(label, "before-undo") == 0; }

/* Removes the oldest automatic snapshots; snapshots made by "dl save" are kept. */
static void prune(const paths_t *p) {
    char **names, path[PATH_SIZE];
    const size_t count = load(p->snaps, &names);
    int kept = 0;
    for (size_t i = 0U; i < count; ++i) {
        const char *label;
        if (entry_id(names[i], NULL, &label) == 0 || !automatic(label) || ++kept <= MAX_AUTOMATIC) continue;
        join(path, p->snaps, names[i]);
        (void)run("rm", "-rf", path, NULL);
    }
    unload(names, count);
}
static long snapshot(const paths_t *p, const char *label) {
    char **names, temp[PATH_SIZE], target[PATH_SIZE], entry[128], stamp[32] = "00000000-000000";
    const size_t count = load(p->snaps, &names);
    const long id = (count > 0U ? entry_id(names[0], NULL, NULL) : 0) + 1;
    unload(names, count);
    const time_t now = time(NULL);
    struct tm parts;
    if (localtime_r(&now, &parts) != NULL) (void)strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &parts);
    (void)snprintf(entry, sizeof(entry), "%06ld_%s_%s", id, stamp, label);
    join(temp, p->snaps, ".tmp");
    join(target, p->snaps, entry);
    if (run("rm", "-rf", temp, NULL) != 0 || run("cp", "-a", p->work, temp) != 0 || rename(temp, target) != 0) return 0;
    return id;
}
/* key: NULL (latest, ignoring before-undo), a number or a name. */
static int find(const paths_t *p, const char *key, char *out) {
    char **names, *end = NULL;
    const size_t count = load(p->snaps, &names);
    const long wanted = key != NULL ? strtol(key, &end, 10) : 0;
    const int numeric = key != NULL && *end == '\0';
    int found = 0;
    for (size_t i = 0U; i < count && !found; ++i) {
        const char *label;
        const long id = entry_id(names[i], NULL, &label);
        if (id == 0) found = key != NULL && strcmp(names[i], key) == 0; /* 0.4 snapshot */
        else if (key == NULL) found = strcmp(label, "before-undo") != 0;
        else found = numeric ? id == wanted : strcmp(label, key) == 0;
        if (found) join(out, p->snaps, names[i]);
    }
    if (!found && key == NULL) {
        char last[PATH_SIZE], saved[80] = "";
        join(last, p->data, "last");
        FILE *f = fopen(last, "r");
        if (f != NULL) {
            if (fgets(saved, sizeof(saved), f) != NULL && saved[0] != '.' && strchr(saved, '/') == NULL) {
                join(out, p->snaps, saved);
                found = access(out, F_OK) == 0;
            }
            (void)fclose(f);
        }
    }
    unload(names, count);
    return found;
}
static int same_file(const char *a, const char *b) {
    FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
    int same = x != NULL && y != NULL;
    while (same) {
        char m[4096], n[4096];
        const size_t i = fread(m, 1, sizeof(m), x), j = fread(n, 1, sizeof(n), y);
        same = i == j && memcmp(m, n, i) == 0;
        if (i == 0U) break;
    }
    if (x != NULL) (void)fclose(x);
    if (y != NULL) (void)fclose(y);
    return same;
}
static int differs(const char *a, const struct stat *x, const char *b, const struct stat *y) {
    if ((x->st_mode & (S_IFMT | 07777)) != (y->st_mode & (S_IFMT | 07777))) return 1;
    if (S_ISREG(x->st_mode)) return x->st_size != y->st_size || !same_file(a, b);
    if (S_ISLNK(x->st_mode)) {
        char m[PATH_SIZE], n[PATH_SIZE];
        const ssize_t i = readlink(a, m, sizeof(m)), j = readlink(b, n, sizeof(n));
        return i != j || i < 0 || memcmp(m, n, (size_t)i) != 0;
    }
    return 0;
}
/* Reports what restoring "snap" would do to "work". removals=0: create/change; 1: delete. */
static int compare(const char *from, const char *to, const char *relative, int removals, FILE *out) {
    DIR *dir = opendir(from);
    if (dir == NULL) return 0;
    int changes = 0;
    const struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char a[PATH_SIZE], b[PATH_SIZE], name[PATH_SIZE];
        join(a, from, entry->d_name);
        join(b, to, entry->d_name);
        if (relative[0] == '\0') (void)snprintf(name, sizeof(name), "%s", entry->d_name);
        else join(name, relative, entry->d_name);
        struct stat x, y;
        if (lstat(a, &x) != 0) continue;
        const int exists = lstat(b, &y) == 0;
        if (!exists) { (void)fprintf(out, "%s %s\n", removals ? "delete" : "create", name); ++changes; }
        else if (!removals && differs(a, &x, b, &y)) { (void)fprintf(out, "change %s\n", name); ++changes; }
        if (S_ISDIR(x.st_mode)) changes += compare(a, b, name, removals, out);
    }
    (void)closedir(dir);
    return changes;
}
static int inside_workspace(const char *work, const char *path) {
    char copy[PATH_SIZE], full[PATH_MAX], root[PATH_MAX];
    struct stat info;
    if (lstat(path, &info) != 0 || realpath(work, root) == NULL) return 0;
    if (S_ISLNK(info.st_mode)) { /* resolve the parent only: rm/mv act on the link itself */
        (void)snprintf(copy, sizeof(copy), "%s", path);
        char *slash = strrchr(copy, '/');
        if (slash != NULL) *slash = '\0';
        if (realpath(slash == NULL ? "." : (copy[0] == '\0' ? "/" : copy), full) == NULL) return 0;
    } else if (realpath(path, full) == NULL) return 0;
    const size_t a = strlen(root), b = strlen(full);
    if (strncmp(full, root, a) == 0 && (full[a] == '/' || full[a] == '\0')) return 1;
    return strncmp(root, full, b) == 0 && root[b] == '/'; /* a parent of the workspace */
}
/* Automatic snapshot before rm, mv or ">" touches the workspace. Non-zero blocks the command. */
int dl_undo_protect(dl_shell_t *shell, const dl_command_t *command, FILE *out) {
    const char *slash = strrchr(command->argv[0], '/');
    const char *program = slash != NULL ? slash + 1 : command->argv[0];
    const int removes = strcmp(program, "rm") == 0 || strcmp(program, "mv") == 0;
    if (!removes && (command->out == NULL || command->append)) return 0;
    paths_t p;
    if (prepare(shell, &p) != 0) return 0;
    int risky = command->out != NULL && !command->append && inside_workspace(p.work, command->out);
    for (int i = 1; removes && i < command->argc && !risky; ++i)
        if (command->argv[i][0] != '-') risky = inside_workspace(p.work, command->argv[i]);
    if (!risky) return 0;
    (void)fflush(out);
    if (snapshot(&p, "auto") == 0) {
        (void)fputs("dl: automatic snapshot failed, command not run\n", out);
        return 1;
    }
    prune(&p);
    return 0;
}
static int valid_name(const char *name) {
    if (name[0] == '\0' || name[0] == '.' || strlen(name) > 64U || automatic(name)) return 0;
    int digits = 1;
    for (const char *c = name; *c != '\0'; ++c) {
        if (!isalnum((unsigned char)*c) && strchr("._-", *c) == NULL) return 0;
        if (!isdigit((unsigned char)*c)) digits = 0;
    }
    return !digits;
}
int dl_undo_command(dl_shell_t *shell, const dl_command_t *command, FILE *out) {
    const char *action = command->argc > 1 ? command->argv[1] : "";
    const char *key = command->argc > 2 ? command->argv[2] : NULL;
    const int save = strcmp(action, "save") == 0, undo = strcmp(action, "undo") == 0;
    const int diff = strcmp(action, "diff") == 0, list = strcmp(action, "list") == 0;
    paths_t p;
    if (command->argc > 3 || !(save || undo || diff || list) || (list && key != NULL) || prepare(shell, &p) != 0) {
        (void)fputs("usage: dl save [name] | dl list | dl diff [name|number] | dl undo [name|number]\n", out);
        return 2;
    }
    if (list) {
        char **names;
        const size_t count = load(p.snaps, &names);
        for (size_t i = 0U; i < count; ++i) {
            const char *stamp, *label;
            const long id = entry_id(names[i], &stamp, &label);
            if (id == 0) (void)fprintf(out, "   -  (0.4 snapshot)     %s\n", names[i]);
            else (void)fprintf(out, "%4ld  %.4s-%.2s-%.2s %.2s:%.2s:%.2s  %s\n", id, stamp, stamp + 4, stamp + 6,
                               stamp + 9, stamp + 11, stamp + 13, label);
        }
        if (count == 0U) (void)fputs("no snapshots yet (use: dl save)\n", out);
        unload(names, count);
        return 0;
    }
    (void)fflush(out);
    if (save) {
        if (key != NULL && !valid_name(key)) { (void)fputs("dl: invalid or reserved name\n", out); return 2; }
        const long id = snapshot(&p, key != NULL ? key : "save");
        if (id == 0) { (void)fputs("dl: save failed\n", out); return 1; }
        (void)fprintf(out, "saved #%ld (~/workspace)\n", id);
        return 0;
    }
    char target[PATH_SIZE], temp[PATH_SIZE], old[PATH_SIZE];
    if ((key != NULL && (key[0] == '.' || strchr(key, '/') != NULL)) || !find(&p, key, target)) {
        (void)fputs("dl: snapshot not found (see: dl list)\n", out);
        return 1;
    }
    if (diff) {
        const int changes = compare(target, p.work, "", 0, out) + compare(p.work, target, "", 1, out);
        if (changes == 0) (void)fputs("no differences\n", out);
        return 0;
    }
    char cwd[PATH_SIZE];
    if (getcwd(cwd, sizeof(cwd)) == NULL) (void)strcpy(cwd, "/");
    join(temp, p.data, "restore");
    join(old, p.data, "replaced");
    /* Copy the target and back up the workspace before touching it. */
    long backup = 0;
    if (run("rm", "-rf", temp, NULL) != 0 || run("cp", "-a", target, temp) != 0 ||
        (backup = snapshot(&p, "before-undo")) == 0 || run("rm", "-rf", old, NULL) != 0 || rename(p.work, old) != 0) {
        (void)fputs("dl: undo failed, workspace unchanged\n", out);
        return 1;
    }
    if (rename(temp, p.work) != 0) { (void)rename(old, p.work); (void)fputs("dl: undo failed\n", out); return 1; }
    (void)run("rm", "-rf", old, NULL);
    if (chdir(cwd) != 0 && chdir(p.work) != 0) (void)fputs("dl: could not re-enter workspace\n", out);
    prune(&p);
    (void)fprintf(out, "restored. Revert with: dl undo %ld\n", backup);
    return 0;
}
