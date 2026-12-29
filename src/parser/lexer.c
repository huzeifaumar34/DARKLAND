#include "darkland/lexer.h"
#include <ctype.h>
#include <dirent.h>
#include <fnmatch.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static int set_error(char *error, size_t size, const char *message) {
    if (error != NULL && size > 0U) (void)snprintf(error, size, "%s", message);
    return -1;
}
static int push_token(dl_token_list_t *tokens, dl_token_type_t type, const char *text,
                      size_t length, char *error, size_t error_size) {
    if (tokens->count >= DL_MAX_TOKENS) return set_error(error, error_size, "too many tokens (limit: 512)");
    if (length > DL_MAX_TOKEN_LENGTH) return set_error(error, error_size, "token is too long (limit: 1024 bytes)");
    dl_token_t *token = &tokens->tokens[tokens->count++];
    token->type = type;
    if (length > 0U && text != NULL) memcpy(token->text, text, length);
    token->text[length] = '\0';
    return 0;
}
typedef struct {
    dl_token_list_t *tokens;
    char *error;
    size_t error_size, length;
    bool started, expand;
    char word[DL_MAX_TOKEN_LENGTH + 1U];
    bool quoted[DL_MAX_TOKEN_LENGTH + 1U];
} lexer_t;

static int add(lexer_t *lx, char c, bool quoted) {
    if (lx->length >= DL_MAX_TOKEN_LENGTH) return set_error(lx->error, lx->error_size, "token is too long (limit: 1024 bytes)");
    lx->word[lx->length] = c;
    lx->quoted[lx->length++] = quoted;
    lx->started = true;
    return 0;
}
/* Matches one path component at a time; returns -1 when the token list is full. */
static int glob_walk(lexer_t *lx, const char *base, const char *pattern) {
    const char *slash = strchr(pattern, '/');
    const size_t length = slash != NULL ? (size_t)(slash - pattern) : strlen(pattern);
    char part[2U * DL_MAX_TOKEN_LENGTH + 1U], path[DL_MAX_TOKEN_LENGTH + 1U];
    memcpy(part, pattern, length);
    part[length] = '\0';
    DIR *dir = opendir(base[0] != '\0' ? base : ".");
    if (dir == NULL) return 0;
    const struct dirent *entry;
    int result = 0;
    while (result == 0 && (entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (fnmatch(part, entry->d_name, FNM_PERIOD) != 0) continue;
        if (snprintf(path, sizeof(path), "%s%s%s", base, entry->d_name, slash != NULL ? "/" : "") >= (int)sizeof(path)) continue;
        struct stat info;
        if (slash != NULL && slash[1] != '\0') result = glob_walk(lx, path, slash + 1);
        else if (slash == NULL || (stat(path, &info) == 0 && S_ISDIR(info.st_mode)))
            result = push_token(lx->tokens, DL_TOKEN_WORD, path, strlen(path), lx->error, lx->error_size);
    }
    (void)closedir(dir);
    return result;
}
static int by_text(const void *a, const void *b) { return strcmp(((const dl_token_t *)a)->text, ((const dl_token_t *)b)->text); }

static int finish_word(lexer_t *lx) {
    if (!lx->started) return 0;
    const size_t length = lx->length, first = lx->tokens->count;
    lx->started = false;
    lx->length = 0U;
    bool wild = false;
    for (size_t i = 0U; i < length; ++i)
        if (!lx->quoted[i] && (lx->word[i] == '*' || lx->word[i] == '?')) wild = true;
    const dl_token_type_t before = first > 0U ? lx->tokens->tokens[first - 1U].type : DL_TOKEN_WORD;
    if (wild && lx->expand && before != DL_TOKEN_IN && before != DL_TOKEN_OUT && before != DL_TOKEN_APPEND) {
        char pattern[2U * DL_MAX_TOKEN_LENGTH + 1U];
        size_t n = 0U;
        for (size_t i = 0U; i < length; ++i) {
            if (lx->quoted[i] && strchr("*?[]\\", lx->word[i]) != NULL) pattern[n++] = '\\';
            pattern[n++] = lx->word[i];
        }
        pattern[n] = '\0';
        const bool absolute = pattern[0] == '/';
        if (glob_walk(lx, absolute ? "/" : "", pattern + (absolute ? 1 : 0)) != 0) return -1;
        if (lx->tokens->count > first) {
            qsort(&lx->tokens->tokens[first], lx->tokens->count - first, sizeof(dl_token_t), by_text);
            return 0;
        }
    }
    return push_token(lx->tokens, DL_TOKEN_WORD, lx->word, length, lx->error, lx->error_size);
}
static bool is_assignment(const lexer_t *lx) {
    size_t i = 0U;
    while (i < lx->length && (isalnum((unsigned char)lx->word[i]) || lx->word[i] == '_')) ++i;
    return i > 0U && i < lx->length && lx->word[i] == '=' && !isdigit((unsigned char)lx->word[0]);
}
/* "$" at line[*i]. Unquoted results are split into words, except in NAME=value. */
static int variable(lexer_t *lx, const char *line, size_t *i, bool quoted, int status) {
    const char *value = NULL;
    char name[128], number[16];
    size_t j = *i + 1U, n = 0U;
    if (line[j] == '?') {
        (void)snprintf(number, sizeof(number), "%d", status);
        value = number;
    } else {
        const bool braces = line[j] == '{';
        if (braces) ++j;
        while ((isalnum((unsigned char)line[j]) || line[j] == '_') && n + 1U < sizeof(name)) name[n++] = line[j++];
        name[n] = '\0';
        if (braces && (line[j] != '}' || n == 0U)) return set_error(lx->error, lx->error_size, "bad variable syntax");
        if (n == 0U) return add(lx, '$', quoted);
        if (!braces) --j;
        value = getenv(name);
    }
    *i = j;
    const bool split = !quoted && !is_assignment(lx);
    for (; value != NULL && *value != '\0'; ++value) {
        if (split && isspace((unsigned char)*value)) { if (finish_word(lx) != 0) return -1; }
        else if (add(lx, *value, quoted) != 0) return -1;
    }
    return 0;
}
static int lex(const char *line, dl_token_list_t *tokens, bool expand, int status, char *error, size_t error_size) {
    if (line == NULL || tokens == NULL) return set_error(error, error_size, "invalid lexer input");
    memset(tokens, 0, sizeof(*tokens));
    const size_t line_length = strlen(line);
    if (line_length > DL_MAX_LINE_LENGTH) return set_error(error, error_size, "command line is too long (limit: 4096 bytes)");
    lexer_t lx = {.tokens = tokens, .error = error, .error_size = error_size, .expand = expand};
    char quote = '\0';
    for (size_t i = 0U; i < line_length; ++i) {
        const char c = line[i], next = line[i + 1U];
        if (quote == '\'') {
            if (c == quote) quote = '\0';
            else if (add(&lx, c, true) != 0) return -1;
            continue;
        }
        if (c == '$' && expand) { if (variable(&lx, line, &i, quote != '\0', status) != 0) return -1; continue; }
        if (quote == '"') {
            if (c == quote) { quote = '\0'; continue; }
            if (c == '\\' && next != '\0' && strchr("\"\\$`", next) != NULL) ++i;
            if (add(&lx, line[i], true) != 0) return -1;
            continue;
        }
        if (c == '\'' || c == '"') { quote = c; lx.started = true; continue; }
        if (c == '\\') {
            if (i + 1U >= line_length) return set_error(error, error_size, "trailing escape character");
            if (add(&lx, line[++i], true) != 0) return -1;
            continue;
        }
        if (c == '~' && expand && !lx.started && (next == '\0' || next == '/' || isspace((unsigned char)next))) {
            const char *home = getenv("HOME");
            for (const char *h = home != NULL ? home : "~"; *h != '\0'; ++h)
                if (add(&lx, *h, true) != 0) return -1;
            continue;
        }
        if (strchr(";&|<>", c) == NULL && !isspace((unsigned char)c)) { if (add(&lx, c, false) != 0) return -1; continue; }
        if (c == '>' && lx.length == 1U && i > 0U && isdigit((unsigned char)line[i - 1U]))
            return set_error(error, error_size, "numbered redirection (like 2>) is not supported");
        if ((c == '>' && (next == '&' || next == '|')) || (c == '<' && next == '<') || (c == '&' && next == '>'))
            return set_error(error, error_size, "unsupported operator");
        if (finish_word(&lx) != 0) return -1;
        if (isspace((unsigned char)c)) continue;
        dl_token_type_t type = c == ';' ? DL_TOKEN_SEMICOLON : c == '<' ? DL_TOKEN_IN : c == '>' ? DL_TOKEN_OUT
                             : c == '&' ? DL_TOKEN_BACKGROUND : DL_TOKEN_PIPE;
        if (next == c && (c == '&' || c == '|' || c == '>')) {
            type = c == '&' ? DL_TOKEN_AND : c == '|' ? DL_TOKEN_OR : DL_TOKEN_APPEND;
            ++i;
        }
        if (push_token(tokens, type, NULL, 0U, error, error_size) != 0) return -1;
    }
    if (quote != '\0') return set_error(error, error_size, "unterminated quote");
    return finish_word(&lx);
}
int dl_lex_line(const char *line, dl_token_list_t *tokens, char *error, size_t error_size) {
    return lex(line, tokens, false, 0, error, error_size);
}
int dl_lex_expand(const char *line, dl_token_list_t *tokens, int status, char *error, size_t error_size) {
    return lex(line, tokens, true, status, error, error_size);
}
