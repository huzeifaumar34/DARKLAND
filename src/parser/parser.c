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
    free(command->in); free(command->out);
    command->in = command->out = NULL;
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
static int parse(const char *line, dl_parse_result_t *result, bool expand, int status, char *error, size_t error_size) {
    if (line == NULL || result == NULL) return set_error(error, error_size, "invalid parser input");
    memset(result, 0, sizeof(*result));
    dl_token_list_t tokens;
    if ((expand ? dl_lex_expand(line, &tokens, status, error, error_size)
                : dl_lex_line(line, &tokens, error, error_size)) != 0) return -1;
    dl_command_t current = {0};
    const char *problem = NULL;
    bool need_command = false;
    for (size_t i = 0U; i < tokens.count && problem == NULL; ++i) {
        const dl_token_t *token = &tokens.tokens[i];
        if (token->type == DL_TOKEN_WORD) {
            if (current.argc >= (int)DL_MAX_ARGS) problem = "too many arguments (limit: 256)";
            else if ((current.argv[current.argc] = strdup(token->text)) == NULL) problem = "out of memory while parsing command";
            else ++current.argc;
        } else if (token->type == DL_TOKEN_IN || token->type == DL_TOKEN_OUT || token->type == DL_TOKEN_APPEND) {
            char **slot = token->type == DL_TOKEN_IN ? &current.in : &current.out;
            if (i + 1U >= tokens.count || tokens.tokens[i + 1U].type != DL_TOKEN_WORD) problem = "redirection requires a file name";
            else if (*slot != NULL) problem = "repeated redirection";
            else if ((*slot = strdup(tokens.tokens[++i].text)) == NULL) problem = "out of memory while parsing command";
            if (token->type == DL_TOKEN_APPEND) current.append = true;
        } else {
            if (current.argc == 0) {
                if (token->type == DL_TOKEN_BACKGROUND) problem = "background operator requires a command";
                else if (token->type == DL_TOKEN_PIPE || token->type == DL_TOKEN_AND || token->type == DL_TOKEN_OR || current.in != NULL || current.out != NULL) problem = "missing command";
                continue;
            }
            current.background = token->type == DL_TOKEN_BACKGROUND;
            current.pipe = token->type == DL_TOKEN_PIPE;
            need_command = current.pipe || token->type == DL_TOKEN_AND || token->type == DL_TOKEN_OR;
            if (finish_command(result, &current, error, error_size) != 0) problem = "too many commands (limit: 32)";
        }
    }
    if (problem == NULL && current.argc == 0 && (need_command || current.in != NULL || current.out != NULL)) problem = "missing command";
    if (problem == NULL && finish_command(result, &current, error, error_size) != 0) problem = "too many commands (limit: 32)";
    if (problem != NULL) {
        destroy_command(&current); dl_parse_result_destroy(result);
        return set_error(error, error_size, problem);
    }
    return 0;
}
int dl_parse_line(const char *line, dl_parse_result_t *result, char *error, size_t error_size) {
    return parse(line, result, false, 0, error, error_size);
}
int dl_parse_expand(const char *line, dl_parse_result_t *result, int status, char *error, size_t error_size) {
    return parse(line, result, true, status, error, error_size);
}
