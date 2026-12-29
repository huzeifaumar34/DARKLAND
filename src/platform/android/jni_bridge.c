#include <jni.h>
#include "darkland/shell.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static dl_shell_t g_shell;
static bool g_initialized = false;
static pthread_mutex_t g_shell_mutex = PTHREAD_MUTEX_INITIALIZER;

static jstring make_result(JNIEnv *env, FILE *stream) {
    if (fflush(stream) != 0 || fseek(stream, 0L, SEEK_END) != 0)
        return (*env)->NewStringUTF(env, "darkland: failed to collect command output\n");
    const long length = ftell(stream);
    if (length < 0L || length > 65536L)
        return (*env)->NewStringUTF(env, "darkland: command output exceeded 64 KiB\n");
    if (fseek(stream, 0L, SEEK_SET) != 0)
        return (*env)->NewStringUTF(env, "darkland: failed to read command output\n");
    char *buffer = (char *)calloc((size_t)length + 1U, 1U);
    if (buffer == NULL) return (*env)->NewStringUTF(env, "darkland: out of memory\n");
    const size_t read_count = fread(buffer, 1U, (size_t)length, stream);
    buffer[read_count] = '\0';
    jstring result = (*env)->NewStringUTF(env, buffer);
    free(buffer);
    return result;
}

JNIEXPORT jstring JNICALL
Java_dev_darkland_NativeBridge_nativeInitialize(JNIEnv *env, jobject thiz, jstring home_directory) {
    (void)thiz;
    const char *home = home_directory != NULL ? (*env)->GetStringUTFChars(env, home_directory, NULL) : NULL;
    (void)pthread_mutex_lock(&g_shell_mutex);
    const int result = g_initialized ? 0 : dl_shell_init(&g_shell, home);
    g_initialized = result == 0;
    (void)pthread_mutex_unlock(&g_shell_mutex);
    if (home != NULL) (*env)->ReleaseStringUTFChars(env, home_directory, home);
    return (*env)->NewStringUTF(env, result == 0
        ? "DARKLAND Core ready. Type 'help' to begin.\n"
        : "DARKLAND Core initialization failed.\n");
}

JNIEXPORT jstring JNICALL
Java_dev_darkland_NativeBridge_nativeExecute(JNIEnv *env, jobject thiz, jstring input) {
    (void)thiz;
    if (input == NULL) return (*env)->NewStringUTF(env, "darkland: empty input\n");
    const char *line = (*env)->GetStringUTFChars(env, input, NULL);
    if (line == NULL) return (*env)->NewStringUTF(env, "darkland: unable to read command\n");
    FILE *stream = tmpfile();
    if (stream == NULL) {
        (*env)->ReleaseStringUTFChars(env, input, line);
        return (*env)->NewStringUTF(env, "darkland: unable to create output stream\n");
    }
    (void)pthread_mutex_lock(&g_shell_mutex);
    int init_status = 0;
    if (!g_initialized) {
        init_status = dl_shell_init(&g_shell, NULL);
        g_initialized = init_status == 0;
    }
    if (g_initialized) (void)dl_shell_execute(&g_shell, line, stream);
    else (void)fputs("darkland: native shell initialization failed\n", stream);
    (void)pthread_mutex_unlock(&g_shell_mutex);
    (*env)->ReleaseStringUTFChars(env, input, line);
    jstring result = make_result(env, stream);
    (void)fclose(stream);
    return result;
}

JNIEXPORT void JNICALL
Java_dev_darkland_NativeBridge_nativeShutdown(JNIEnv *env, jobject thiz) {
    (void)env; (void)thiz;
    (void)pthread_mutex_lock(&g_shell_mutex);
    if (g_initialized) { dl_shell_destroy(&g_shell); g_initialized = false; }
    (void)pthread_mutex_unlock(&g_shell_mutex);
}
