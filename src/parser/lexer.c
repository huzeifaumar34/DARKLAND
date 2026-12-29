#include "darkland/lexer.h"
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static int set_error(char *error, size_t size, const char *message) {
    if (error != NULL && size > 0U) (void)snprintf(error, size, "%s", message);
    return -1;
}
static int push_token(dl_token_list_t *tokens, dl_token_type_t type, const char *text,
                      size_t length, char *error, size_t error_size) {
    if (tokens->count >= DL_MAX_TOKENS) return set_error(error, error_size, "too many tokens (limit: 256)");
    if (length > DL_MAX_TOKEN_LENGTH) return set_error(error, error_size, "token is too long (limit: 1024 bytes)");
    dl_token_t *token = &tokens->tokens[tokens->count++];
    token->type = type;
    if (length > 0U && text != NULL) memcpy(token->text, text, length);
    token->text[length] = '\0';
    return 0;
}
int dl_lex_line(const char *line, dl_token_list_t *tokens, char *error, size_t error_size) {
    if (line == NULL || tokens == NULL) return set_error(error, error_size, "invalid lexer input");
    memset(tokens, 0, sizeof(*tokens));
    const size_t line_length = strlen(line);
    if (line_length > DL_MAX_LINE_LENGTH) return set_error(error, error_size, "command line is too long (limit: 4096 bytes)");
    char word[DL_MAX_TOKEN_LENGTH + 1U];
    size_t word_length = 0U;
    bool word_started = false;
    char quote = '\0';
    for (size_t i = 0U; i < line_length; ++i) {
        const char current = line[i];
        if (quote != '\0') {
            if (current == quote) { quote = '\0'; continue; }
            if (current == '\\' && quote == '"' && i + 1U < line_length &&
                strchr("\"\\$`", line[i + 1U]) != NULL) ++i;
            if (word_length >= DL_MAX_TOKEN_LENGTH) return set_error(error, error_size, "token is too long (limit: 1024 bytes)");
            word[word_length++] = line[i];
            word_started = true;
            continue;
        }
        if (current == '\'' || current == '"') { quote = current; word_started = true; continue; }
        if (current == '\\') {
            if (i + 1U >= line_length) return set_error(error, error_size, "trailing escape character");
            ++i;
            if (word_length >= DL_MAX_TOKEN_LENGTH) return set_error(error, error_size, "token is too long (limit: 1024 bytes)");
            word[word_length++] = line[i];
            word_started = true;
            continue;
        }
        if (current == ';' || current == '&' || current == '|' || current == '<' || current == '>' || isspace((unsigned char)current) != 0) {
            if (current == '>' && word_started && word_length == 1U && i > 0U && line[i - 1U] >= '0' && line[i - 1U] <= '9')
                return set_error(error, error_size, "numbered redirection (like 2>) is not supported");
            if ((current == '|' && i + 1U < line_length && line[i + 1U] == '|') ||
                (current == '>' && i + 1U < line_length && (line[i + 1U] == '&' || line[i + 1U] == '|')) ||
                (current == '<' && i + 1U < line_length && line[i + 1U] == '<') ||
                (current == '&' && i + 1U < line_length && (line[i + 1U] == '&' || line[i + 1U] == '>')))
                return set_error(error, error_size, "unsupported operator");
            if (word_started) {
                if (push_token(tokens, DL_TOKEN_WORD, word, word_length, error, error_size) != 0) return -1;
                word_length = 0U; word_started = false;
            }
            if (current == ';' && push_token(tokens, DL_TOKEN_SEMICOLON, NULL, 0U, error, error_size) != 0) return -1;
            if (current == '&' && push_token(tokens, DL_TOKEN_BACKGROUND, NULL, 0U, error, error_size) != 0) return -1;
            if (current == '|' && push_token(tokens, DL_TOKEN_PIPE, NULL, 0U, error, error_size) != 0) return -1;
            if (current == '<' && push_token(tokens, DL_TOKEN_IN, NULL, 0U, error, error_size) != 0) return -1;
            if (current == '>') {
                dl_token_type_t type = DL_TOKEN_OUT;
                if (i + 1U < line_length && line[i + 1U] == '>') { type = DL_TOKEN_APPEND; ++i; }
                if (push_token(tokens, type, NULL, 0U, error, error_size) != 0) return -1;
            }
            continue;
        }
        if (word_length >= DL_MAX_TOKEN_LENGTH) return set_error(error, error_size, "token is too long (limit: 1024 bytes)");
        word[word_length++] = current; word_started = true;
    }
    if (quote != '\0') return set_error(error, error_size, "unterminated quote");
    if (word_started && push_token(tokens, DL_TOKEN_WORD, word, word_length, error, error_size) != 0) return -1;
    return 0;
}
