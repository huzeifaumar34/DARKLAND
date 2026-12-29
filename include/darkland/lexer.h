#ifndef DARKLAND_LEXER_H
#define DARKLAND_LEXER_H
#include <stddef.h>
#include "darkland/common.h"
typedef enum { DL_TOKEN_WORD = 0, DL_TOKEN_SEMICOLON, DL_TOKEN_BACKGROUND, DL_TOKEN_PIPE, DL_TOKEN_IN, DL_TOKEN_OUT, DL_TOKEN_APPEND, DL_TOKEN_AND, DL_TOKEN_OR } dl_token_type_t;
typedef struct { dl_token_type_t type; char text[DL_MAX_TOKEN_LENGTH + 1U]; } dl_token_t;
typedef struct { size_t count; dl_token_t tokens[DL_MAX_TOKENS]; } dl_token_list_t;
int dl_lex_line(const char *line, dl_token_list_t *tokens, char *error, size_t error_size);
/* Same, but expands ~, variables ($? is "status") and wildcards. */
int dl_lex_expand(const char *line, dl_token_list_t *tokens, int status, char *error, size_t error_size);
#endif
