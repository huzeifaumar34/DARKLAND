#ifndef DARKLAND_PARSER_H
#define DARKLAND_PARSER_H
#include <stdbool.h>
#include <stddef.h>
#include "darkland/common.h"
typedef struct { int argc; char *argv[DL_MAX_ARGS + 1U]; bool background; bool pipe; bool append; char *in; char *out; } dl_command_t;
typedef struct { size_t count; dl_command_t commands[DL_MAX_COMMANDS]; } dl_parse_result_t;
int dl_parse_line(const char *line, dl_parse_result_t *result, char *error, size_t error_size);
int dl_parse_expand(const char *line, dl_parse_result_t *result, int status, char *error, size_t error_size);
void dl_parse_result_destroy(dl_parse_result_t *result);
#endif
