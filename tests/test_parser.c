#include "darkland/parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void test_quotes_and_escapes(void) {
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line("echo \"hello world\" 'two words' escaped\\ value", &result, error, sizeof(error)) == 0);
    assert(result.count == 1U && result.commands[0].argc == 4);
    assert(strcmp(result.commands[0].argv[1], "hello world") == 0);
    assert(strcmp(result.commands[0].argv[2], "two words") == 0);
    assert(strcmp(result.commands[0].argv[3], "escaped value") == 0);
    dl_parse_result_destroy(&result);
}
static void test_command_sequence_and_background(void) {
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line("echo one; sleep 1 & echo three", &result, error, sizeof(error)) == 0);
    assert(result.count == 3U && !result.commands[0].background && result.commands[1].background && !result.commands[2].background);
    dl_parse_result_destroy(&result);
}
static void test_empty_quotes(void) {
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line("echo \"\"", &result, error, sizeof(error)) == 0);
    assert(result.count == 1U && result.commands[0].argc == 2);
    assert(strcmp(result.commands[0].argv[1], "") == 0); dl_parse_result_destroy(&result);
}
static void test_invalid_quotes(void) {
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line("echo 'unfinished", &result, error, sizeof(error)) != 0);
    assert(strstr(error, "unterminated") != NULL);
}
static void test_invalid_background(void) {
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line("&", &result, error, sizeof(error)) != 0);
}
static void test_argument_limit(void) {
    char line[2U * DL_MAX_ARGS + 16U] = "echo";
    for (size_t i = 0U; i < DL_MAX_ARGS; ++i) (void)strcat(line, " x");
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line(line, &result, error, sizeof(error)) != 0);
    assert(strstr(error, "too many arguments") != NULL);
}
static void test_command_limit(void) {
    char line[256] = "";
    for (size_t i = 0U; i < DL_MAX_COMMANDS + 1U; ++i) (void)strcat(line, "x;");
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line(line, &result, error, sizeof(error)) != 0);
    assert(strstr(error, "too many commands") != NULL);
}
static void test_line_limit(void) {
    char line[DL_MAX_LINE_LENGTH + 2U]; memset(line, 'x', sizeof(line) - 1U); line[sizeof(line) - 1U] = '\0';
    dl_parse_result_t result; char error[256];
    assert(dl_parse_line(line, &result, error, sizeof(error)) != 0);
    assert(strstr(error, "too long") != NULL);
}
int main(void) {
    test_quotes_and_escapes(); test_command_sequence_and_background(); test_empty_quotes();
    test_invalid_quotes(); test_invalid_background(); test_argument_limit(); test_command_limit(); test_line_limit();
    (void)puts("parser tests: all passed"); return 0;
}
