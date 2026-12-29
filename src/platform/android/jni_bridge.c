#include <jni.h>
#include "darkland/shell.h"
#include <limits.h>
#include <pty.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* Starts the shell on its own pseudo-terminal; returns the master fd or -1. */
JNIEXPORT jint JNICALL
Java_dev_darkland_NativeBridge_start(JNIEnv *env, jobject thiz, jstring home_directory, jint columns) {
    (void)thiz;
    const char *home = (*env)->GetStringUTFChars(env, home_directory, NULL);
    if (home == NULL) return -1;
    struct winsize size = {.ws_row = 30, .ws_col = (unsigned short)columns};
    int master = -1;
    const pid_t pid = forkpty(&master, NULL, NULL, &size);
    if (pid == 0) {
        static dl_shell_t shell;
        char work[DL_MAX_LINE_LENGTH];
        (void)setenv("TERM", "xterm", 1);
        static char real_home[PATH_MAX];
        if (realpath(home, real_home) != NULL) home = real_home;
        if (dl_shell_init(&shell, home) != 0) _exit(1);
        (void)snprintf(work, sizeof(work), "%s/workspace", home);
        (void)mkdir(work, 0700);
        if (chdir(work) != 0) (void)chdir(home);
        const int status = dl_repl(&shell);
        (void)fflush(stdout);
        _exit(status);
    }
    (*env)->ReleaseStringUTFChars(env, home_directory, home);
    return pid < 0 ? -1 : master;
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_reap(JNIEnv *env, jobject thiz) {
    (void)env; (void)thiz;
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_resize(JNIEnv *env, jobject thiz, jint fd, jint rows, jint columns) {
    (void)env; (void)thiz;
    struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)columns};
    (void)ioctl(fd, TIOCSWINSZ, &size);
}
