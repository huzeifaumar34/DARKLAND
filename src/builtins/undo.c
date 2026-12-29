#include "darkland/shell.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH_SIZE (DL_MAX_LINE_LENGTH + 128U)

static int run(const char *program, const char *flag, const char *a, const char *b) {
    const pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        (void)execlp(program, program, flag, a, b, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int valid_name(const char *name) {
    if (name[0] == '\0' || name[0] == '.' || strlen(name) > 64U) return 0;
    for (const char *p = name; *p != '\0'; ++p)
        if (!isalnum((unsigned char)*p) && strchr("._-", *p) == NULL) return 0;
    return 1;
}

int dl_undo_command(dl_shell_t *shell, const dl_command_t *command, FILE *out) {
    const char *action = command->argc > 1 ? command->argv[1] : "";
    const char *name = command->argc > 2 ? command->argv[2] : NULL;
    if (command->argc > 3 || shell->home[0] == '\0') goto usage;
    char work[PATH_SIZE], data[PATH_SIZE], snaps[PATH_SIZE], last[PATH_SIZE];
    char target[PATH_SIZE], temp[PATH_SIZE];
    (void)snprintf(work, sizeof(work), "%s/workspace", shell->home);
    (void)snprintf(data, sizeof(data), "%s/.darkland", shell->home);
    (void)snprintf(snaps, sizeof(snaps), "%s/.darkland/snapshots", shell->home);
    (void)snprintf(last, sizeof(last), "%s/.darkland/last", shell->home);
    (void)mkdir(work, 0700); (void)mkdir(data, 0700); (void)mkdir(snaps, 0700);

    if (strcmp(action, "list") == 0) {
        DIR *dir = opendir(snaps);
        int count = 0;
        const struct dirent *entry;
        while (dir != NULL && (entry = readdir(dir)) != NULL) if (entry->d_name[0] != '.') ++count;
        if (dir != NULL) (void)closedir(dir);
        if (count == 0) { (void)fputs("no snapshots yet (use: dl save)\n", out); return 0; }
    }
    if (strcmp(action, "list") == 0) return run("ls", "-1", snaps, NULL) == 0 ? 0 : 1;

    char saved[80] = "";
    if (strcmp(action, "save") == 0) {
        if (name == NULL) name = "last-save";
    } else if (strcmp(action, "undo") == 0) {
        if (name == NULL) {
            FILE *f = fopen(last, "r");
            if (f != NULL) { if (fgets(saved, sizeof(saved), f) != NULL) name = saved; (void)fclose(f); }
            if (name == NULL) { (void)fputs("dl: nothing saved yet\n", out); return 1; }
        }
    } else goto usage;
    if (!valid_name(name)) { (void)fputs("dl: invalid name (use letters, numbers, . _ -)\n", out); return 2; }
    (void)snprintf(target, sizeof(target), "%s/%s", snaps, name);
    (void)fflush(out);

    if (action[0] == 's') {
        (void)snprintf(temp, sizeof(temp), "%s/.tmp", snaps);
        if (run("rm", "-rf", temp, NULL) != 0 || run("cp", "-a", work, temp) != 0 ||
            run("rm", "-rf", target, NULL) != 0 || rename(temp, target) != 0) {
            (void)fputs("dl: save failed\n", out); return 1;
        }
        FILE *f = fopen(last, "w");
        if (f != NULL) { (void)fputs(name, f); (void)fclose(f); }
        (void)fprintf(out, "saved '%s' (~/workspace)\n", name);
        return 0;
    }
    struct stat info;
    if (stat(target, &info) != 0) { (void)fprintf(out, "dl: no snapshot '%s'\n", name); return 1; }
    char cwd[PATH_SIZE], backup[PATH_SIZE];
    if (getcwd(cwd, sizeof(cwd)) == NULL) (void)strcpy(cwd, "/");
    (void)snprintf(temp, sizeof(temp), "%s/.darkland/restore", shell->home);
    (void)snprintf(backup, sizeof(backup), "%s/before-undo", snaps);
    /* Copy first, so a failed restore leaves the workspace untouched. */
    if (run("rm", "-rf", temp, NULL) != 0 || run("cp", "-a", target, temp) != 0 ||
        run("rm", "-rf", backup, NULL) != 0 || rename(work, backup) != 0) {
        (void)fputs("dl: undo failed, workspace unchanged\n", out); return 1;
    }
    if (rename(temp, work) != 0) { (void)rename(backup, work); (void)fputs("dl: undo failed\n", out); return 1; }
    if (chdir(cwd) != 0 && chdir(work) != 0) (void)fputs("dl: could not re-enter workspace\n", out);
    (void)fprintf(out, "restored '%s'. Revert with: dl undo before-undo\n", name);
    return 0;
usage:
    (void)fputs("usage: dl save [name] | dl undo [name] | dl list\n", out);
    return 2;
}
