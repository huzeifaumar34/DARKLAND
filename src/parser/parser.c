#include "darkland/parser.h"
#include "darkland/lexer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int set_error(char *error, size_t size, const char *message) {
    if (error != NULL && size > 0U) (void)snprintf(error, size, "%s", message);
    return -1;
}
static void destroy_command(dl_command_t *command) {
    for (int i = 0; i < command->argc; ++i) { free(command->argv[i]); command->argv[i] = NULL; }
    command->argc = 0;
}
void dl_parse_result_destroy(dl_parse_result_t *result) {
    if (result == NULL) return;
    for (size_t i = 0U; i < result->count; ++i) destroy_command(&result->commands[i]);
    memset(result, 0, sizeof(*result));
}
static int finish_command(dl_parse_result_t *result, dl_command_t *current, char *error, size_t size) {
    if (current->argc == 0) return 0;
    if (result->count >= DL_MAX_COMMANDS) return set_error(error, size, "too many commands (limit: 32)");
    current->argv[current->argc] = NULL;
    result->commands[result->count++] = *current;
    memset(current, 0, sizeof(*current));
    return 0;
}
int dl_parse_line(const char *line, dl_parse_result_t *result, char *error, size_t error_size) {
    if (line == NULL || result == NULL) return set_error(error, error_size, "invalid parser input");
    memset(result, 0, sizeof(*result));
    dl_token_list_t tokens;
    if (dl_lex_line(line, &tokens, error, error_size) != 0) return -1;
    dl_command_t current = {0};
    for (size_t i = 0U; i < tokens.count; ++i) {
        const dl_token_t *token = &tokens.tokens[i];
        if (token->type == DL_TOKEN_WORD) {
            if (current.argc >= (int)DL_MAX_ARGS) {
                destroy_command(&current); dl_parse_result_destroy(result);
                return set_error(error, error_size, "too many arguments (limit: 64)");
            }
            char *copy = strdup(token->text);
            if (copy == NULL) {
                destroy_command(&current); dl_parse_result_destroy(result);
                return set_error(error, error_size, "out of memory while parsing command");
            }
            current.argv[current.argc++] = copy;
        } else if (token->type == DL_TOKEN_BACKGROUND) {
            if (current.argc == 0) {
                destroy_command(&current); dl_parse_result_destroy(result);
                return set_error(error, error_size, "background operator requires a command");
            }
            current.background = true;
            if (finish_command(result, &current, error, error_size) != 0) {
                destroy_command(&current); dl_parse_result_destroy(result); return -1;
            }
        } else if (token->type == DL_TOKEN_SEMICOLON) {
            if (finish_command(result, &current, error, error_size) != 0) {
                destroy_command(&current); dl_parse_result_destroy(result); return -1;
            }
        }
    }
    if (finish_command(result, &current, error, error_size) != 0) {
        destroy_command(&current); dl_parse_result_destroy(result); return -1;
    }
    return 0;
}
