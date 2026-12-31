#include "darkland/shell.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static void read_stream(FILE *stream, char *buffer, size_t size) {
    assert(fflush(stream) == 0); assert(fseek(stream, 0L, SEEK_SET) == 0);
    const size_t count = fread(buffer, 1U, size - 1U, stream); buffer[count] = '\0';
}
static void test_echo_and_version(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "echo \"hello world\"", stream) == 0);
    char output[256]; read_stream(stream, output, sizeof(output));
    assert(strcmp(output, "hello world\n") == 0); assert(fclose(stream) == 0);
    stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "version", stream) == 0); read_stream(stream, output, sizeof(output));
    assert(strstr(output, "DARKLAND 0.11.0") != NULL); assert(fclose(stream) == 0);
}
static void test_sequences(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "echo first; echo second", stream) == 0);
    char output[256]; read_stream(stream, output, sizeof(output));
    assert(strcmp(output, "first\nsecond\n") == 0); assert(fclose(stream) == 0);
}
static void test_cd_and_previous_directory(dl_shell_t *shell) {
    char original[4096]; assert(getcwd(original, sizeof(original)) != NULL);
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "cd /tmp", stream) == 0);
    assert(dl_shell_execute(shell, "pwd", stream) == 0);
    assert(dl_shell_execute(shell, "cd -", stream) == 0);
    assert(dl_shell_execute(shell, "pwd", stream) == 0);
    char output[4096]; read_stream(stream, output, sizeof(output));
    assert(strstr(output, "/tmp\n") != NULL && strstr(output, original) != NULL);
    assert(fclose(stream) == 0);
}
static void test_background_builtin_rejected(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "cd / &", stream) == 2);
    char output[256]; read_stream(stream, output, sizeof(output));
    assert(strstr(output, "built-ins cannot run in the background") != NULL);
    assert(fclose(stream) == 0);
    stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "echo should-not-run &", stream) == 2);
    read_stream(stream, output, sizeof(output));
    assert(strstr(output, "should-not-run") == NULL); assert(fclose(stream) == 0);
}
static void test_kill_rejects_reserved_pid(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "kill 1", stream) == 2); assert(fclose(stream) == 0);
}
static void test_external_process(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "true", stream) == 0); assert(fclose(stream) == 0);
}
static void test_missing_command(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "darkland-command-that-does-not-exist", stream) == 127);
    char output[256]; read_stream(stream, output, sizeof(output));
    assert(strstr(output, "darkland-command-that-does-not-exist") != NULL); assert(fclose(stream) == 0);
}
static void test_background_job(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "sleep 0.05 &", stream) == 0);
    assert(dl_shell_wait_jobs(shell, stream) == 0); assert(fclose(stream) == 0);
}
static void test_parse_error(dl_shell_t *shell) {
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(shell, "echo 'broken", stream) == 2);
    char output[256]; read_stream(stream, output, sizeof(output));
    assert(strstr(output, "parse error") != NULL); assert(fclose(stream) == 0);
}
static void test_exit_status(void) {
    dl_shell_t shell; assert(dl_shell_init(&shell, NULL) == 0);
    FILE *stream = tmpfile(); assert(stream != NULL);
    assert(dl_shell_execute(&shell, "exit 42", stream) == 42);
    assert(shell.should_exit && shell.exit_status == 42);
    assert(fclose(stream) == 0); dl_shell_destroy(&shell);
}
int main(void) {
    char temporary_directory[] = "/tmp/darkland-test-XXXXXX";
    char *created = mkdtemp(temporary_directory); assert(created != NULL);
    dl_shell_t shell; assert(dl_shell_init(&shell, created) == 0);
    test_echo_and_version(&shell); test_sequences(&shell); test_cd_and_previous_directory(&shell);
    test_background_builtin_rejected(&shell); test_kill_rejects_reserved_pid(&shell);
    test_external_process(&shell); test_missing_command(&shell); test_background_job(&shell); test_parse_error(&shell);
    dl_shell_destroy(&shell); (void)rmdir(created); test_exit_status();
    (void)puts("shell tests: all passed"); return 0;
}
