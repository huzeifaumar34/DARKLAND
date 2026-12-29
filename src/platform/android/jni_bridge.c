#include <jni.h>
#include <fcntl.h>
#include <signal.h>
#include "darkland/shell.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <pty.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

/* Runs the shell executable on its own pseudo-terminal; returns the master fd or -1.
 * Everything is prepared before forkpty: the child of a JVM may only call async-signal-safe code. */
JNIEXPORT jint JNICALL
Java_dev_darkland_NativeBridge_start(JNIEnv *env, jobject thiz, jstring shell_path, jstring home_directory, jint columns) {
    (void)thiz;
    const char *path = (*env)->GetStringUTFChars(env, shell_path, NULL);
    const char *home = (*env)->GetStringUTFChars(env, home_directory, NULL);
    int master = -1;
    pid_t pid = -1;
    if (path != NULL && home != NULL) {
        char real_home[PATH_MAX], home_entry[PATH_MAX + 8], work[PATH_MAX + 16];
        if (realpath(home, real_home) == NULL) (void)snprintf(real_home, sizeof(real_home), "%s", home);
        (void)snprintf(home_entry, sizeof(home_entry), "HOME=%s", real_home);
        (void)snprintf(work, sizeof(work), "%s/workspace", real_home);
        (void)mkdir(work, 0700);
        size_t count = 0U, used = 0U;
        while (environ[count] != NULL) ++count;
        char **variables = calloc(count + 3U, sizeof(*variables));
        if (variables != NULL) {
            for (size_t i = 0U; i < count; ++i)
                if (strncmp(environ[i], "HOME=", 5) != 0 && strncmp(environ[i], "TERM=", 5) != 0) variables[used++] = environ[i];
            variables[used++] = home_entry;
            variables[used++] = "TERM=xterm";
            char *const arguments[] = {"darkland", NULL};
            struct winsize size = {.ws_row = 30, .ws_col = (unsigned short)columns};
            pid = forkpty(&master, NULL, NULL, &size);
            if (pid == 0) {
                if (chdir(work) != 0) (void)chdir(real_home);
                (void)execve(path, arguments, variables);
                _exit(127);
            }
            free(variables);
            /* Other sessions must not inherit this terminal. */
            if (pid > 0) (void)fcntl(master, F_SETFD, FD_CLOEXEC);
        }
    }
    if (path != NULL) (*env)->ReleaseStringUTFChars(env, shell_path, path);
    if (home != NULL) (*env)->ReleaseStringUTFChars(env, home_directory, home);
    return pid < 0 ? -1 : master;
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_reap(JNIEnv *env, jobject thiz) {
    (void)env; (void)thiz;
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_hangup(JNIEnv *env, jobject thiz, jint fd) {
    (void)env; (void)thiz;
    pid_t group = 0, session = 0;
    if (ioctl(fd, TIOCGPGRP, &group) == 0 && group > 1) (void)kill(-group, SIGHUP);
    if (ioctl(fd, TIOCGSID, &session) == 0 && session > 1) (void)kill(session, SIGKILL);
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_resize(JNIEnv *env, jobject thiz, jint fd, jint rows, jint columns) {
    (void)env; (void)thiz;
    struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)columns};
    (void)ioctl(fd, TIOCSWINSZ, &size);
}
