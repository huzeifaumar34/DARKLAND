#include "darkland/process.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

int dl_nanico(int argc, char **argv);

static dl_job_t *allocate_job(dl_shell_t *shell) {
    for (size_t i = 0U; i < DL_MAX_JOBS; ++i)
        if (!shell->jobs[i].active && shell->jobs[i].pid == 0) return &shell->jobs[i];
    for (size_t i = 0U; i < DL_MAX_JOBS; ++i) {
        if (!shell->jobs[i].active) { memset(&shell->jobs[i], 0, sizeof(shell->jobs[i])); return &shell->jobs[i]; }
    }
    return NULL;
}
static int wait_for_pid(pid_t pid, int *status) {
    pid_t result;
    do { result = waitpid(pid, status, 0); } while (result < 0 && errno == EINTR);
    return result < 0 ? -1 : 0;
}
void dl_process_reap(dl_shell_t *shell, FILE *output, bool announce) {
    if (shell == NULL) return;
    for (size_t i = 0U; i < DL_MAX_JOBS; ++i) {
        dl_job_t *job = &shell->jobs[i];
        if (!job->active) continue;
        int status = 0;
        const pid_t result = waitpid(job->pid, &status, WNOHANG);
        if (result == job->pid) {
            job->active = false;
            job->status = WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1);
            if (announce && output != NULL) (void)fprintf(output, "[job %d] finished with status %d: %s\n", job->id, job->status, job->command);
        } else if (result < 0 && errno == ECHILD) { job->active = false; job->status = 1; }
    }
}
int dl_process_wait_all(dl_shell_t *shell, FILE *output) {
    if (shell == NULL) return 1;
    int last_status = 0;
    for (size_t i = 0U; i < DL_MAX_JOBS; ++i) {
        dl_job_t *job = &shell->jobs[i];
        if (!job->active) continue;
        int status = 0;
        if (wait_for_pid(job->pid, &status) != 0) {
            if (output != NULL) (void)fprintf(output, "darkland: wait: %s\n", strerror(errno));
            job->active = false; job->status = 1; last_status = 1; continue;
        }
        job->active = false;
        job->status = WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1);
        last_status = job->status;
        if (output != NULL) (void)fprintf(output, "[job %d] finished with status %d: %s\n", job->id, job->status, job->command);
    }
    return last_status;
}
int dl_process_execute(dl_shell_t *shell, const dl_command_t *command, FILE *output) {
    if (shell == NULL || command == NULL || command->argc == 0 || output == NULL) return 1;
    dl_process_reap(shell, output, false);
    dl_job_t *job = NULL;
    if (command->background) {
        job = allocate_job(shell);
        if (job == NULL) { (void)fprintf(output, "darkland: job table is full (limit: %u)\n", (unsigned)DL_MAX_JOBS); return 1; }
    }
    (void)fflush(output);
    const size_t command_name_length = strlen(command->argv[0]);
    const pid_t pid = fork();
    if (pid < 0) { (void)fprintf(output, "darkland: fork: %s\n", strerror(errno)); return 1; }
    if (pid == 0) {
        if (command->background) (void)setpgid(0, 0);
        (void)signal(SIGQUIT, SIG_DFL);
        (void)signal(SIGTSTP, SIG_IGN);
        (void)signal(SIGINT, SIG_DFL);
        (void)signal(SIGTERM, SIG_DFL);
        if (command->background && isatty(fileno(output)) == 0) {
            const int null_fd = open("/dev/null", O_WRONLY);
            if (null_fd >= 0) { (void)dup2(null_fd, STDOUT_FILENO); (void)dup2(null_fd, STDERR_FILENO); (void)close(null_fd); }
        } else {
            (void)dup2(fileno(output), STDOUT_FILENO);
            (void)dup2(fileno(output), STDERR_FILENO);
        }
        if (strcmp(command->argv[0], "nanico") == 0) {
            const int result = dl_nanico(command->argc, (char **)command->argv);
            (void)fflush(NULL);
            _exit(result);
        }
        execvp(command->argv[0], command->argv);
        const int saved_errno = errno;
        static const char prefix[] = "darkland: ";
        const char *suffix = saved_errno == ENOENT ? ": command not found\n" : ": cannot execute\n";
        (void)write(STDERR_FILENO, prefix, sizeof(prefix) - 1U);
        (void)write(STDERR_FILENO, command->argv[0], command_name_length);
        (void)write(STDERR_FILENO, suffix, strlen(suffix));
        _exit(saved_errno == ENOENT ? 127 : 126);
    }
    if (command->background) {
        memset(job, 0, sizeof(*job));
        job->id = shell->next_job_id++;
        job->pid = pid; job->active = true;
        (void)snprintf(job->command, sizeof(job->command), "%s", command->argv[0]);
        (void)fprintf(output, "[job %d] %ld\n", job->id, (long)pid);
        return 0;
    }
    int status = 0;
    if (wait_for_pid(pid, &status) != 0) { (void)fprintf(output, "darkland: waitpid: %s\n", strerror(errno)); return 1; }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}
