#ifndef PARSE_PROMPT_EDIT_H
#define PARSE_PROMPT_EDIT_H
#include "parse/foundation.h"

/* Distances from the end keep a zero-initialized caret at the end of a
   freshly populated completion or history entry. */
typedef struct {
    size_t point, anchor;
} PromptSelection;

void prompt_move(PromptSelection *sel, const ParseString *input, int direction, bool word,
                 bool extend);
ParseStatus prompt_edit(PromptSelection *sel, ParseString *input, const char *s, size_t n);
#endif
