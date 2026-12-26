#ifndef PARSE_SERVICES_H
#define PARSE_SERVICES_H
#include "parse/editor.h"
#include <SDL3/SDL.h>
typedef struct {
    SDL_Process *process;
    SDL_IOStream *output;
    ParseString bytes;
    bool truncated;
    ParseString directory, program, destination;
    bool compiling;
    char detail[512];
} ParseJob;
ParseStatus parse_job_start(ParseJob *job, const char *const *argv);
/* A NULL destination runs the saved source. Compiler overrides are executable paths. */
ParseStatus parse_job_c(ParseJob *job, const char *source, const char *destination, const char *cc,
                        const char *tcc);
ParseStatus parse_job_start_command(ParseJob *job, const char *command);
bool parse_job_poll(ParseJob *job, int *exitcode);
void parse_job_cancel(ParseJob *job);
void parse_job_destroy(ParseJob *job);
ParseStatus parse_job_output(ParseJob *job, ParseString *out);
typedef struct {
    ParseString path, name;
    SDL_PathType type;
} ParseDirectoryEntry;
typedef struct {
    ParseVector entries;
    ParseString path;
    ParseBuffer *buffer;
} ParseDirectory;
/* Preflight a bounded regular file tree. An I/O failure can leave partial output. */
ParseStatus parse_directory_copy(const char *source, const char *destination);
ParseStatus parse_directory_open(ParseDirectory *d, ParseEditor *e, const char *path);
void parse_directory_destroy(ParseDirectory *d);
const ParseDirectoryEntry *parse_directory_entry(ParseDirectory *d, size_t line);
#endif
