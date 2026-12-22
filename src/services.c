#include "parse/services.h"
#include "utf8proc.h"
#include <stdlib.h>
#include <string.h>
ParseStatus parse_job_start(ParseJob *j, const char *const *args) {
    if (j->process)
        return PARSE_CONFLICT;
    if (!args || !args[0])
        return PARSE_INVALID;
    parse_string_destroy(&j->bytes);
    j->truncated = false;
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props)
        return PARSE_NOMEM;
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    j->process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!j->process)
        return PARSE_IO;
    j->output = SDL_GetProcessOutput(j->process);
    return PARSE_OK;
}

ParseStatus parse_job_start_command(ParseJob *j, const char *command) {
    if (!command)
        return PARSE_INVALID;
    ParseVector tokens;
    parse_vector_init(&tokens, sizeof(ParseString));
    ParseStatus r = PARSE_OK;
    const char *p = command;
    while (!r && *p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p)
            break;
        ParseString token = {0};
        char quote = 0;
        while (*p) {
            char c = *p++;
            if (quote) {
                if (c == quote) {
                    quote = 0;
                    continue;
                }
            } else {
                if (c == ' ' || c == '\t')
                    break;
                if (c == '"' || c == '\'') {
                    quote = c;
                    continue;
                }
            }
            r = parse_string_append(&token, &c, 1);
            if (r)
                break;
        }
        if (quote)
            r = PARSE_INVALID;
        if (!r && !token.data)
            r = parse_string_append(&token, "", 0);
        if (!r)
            r = parse_vector_push(&tokens, &token);
        if (r)
            parse_string_destroy(&token);
    }
    ParseVector args;
    parse_vector_init(&args, sizeof(char *));
    for (size_t i = 0; !r && i < tokens.len; i++) {
        ParseString *s = parse_vector_at(&tokens, i);
        r = parse_vector_push(&args, &s->data);
    }
    char *nil = NULL;
    if (!r && !tokens.len)
        r = PARSE_INVALID;
    if (!r)
        r = parse_vector_push(&args, &nil);
    if (!r)
        r = parse_job_start(j, (const char *const *)args.data);
    parse_vector_destroy(&args);
    for (size_t i = 0; i < tokens.len; i++)
        parse_string_destroy(parse_vector_at(&tokens, i));
    parse_vector_destroy(&tokens);
    return r;
}
static void drain(ParseJob *j) {
    if (!j->output)
        return;
    char chunk[4096];
    for (int i = 0; i < 16; i++) {
        size_t n = SDL_ReadIO(j->output, chunk, sizeof chunk);
        if (!n)
            break;
        if (j->bytes.len + n <= 1024 * 1024) {
            if (parse_string_append(&j->bytes, chunk, n))
                j->truncated = true;
        } else
            j->truncated = true;
    }
}
bool parse_job_poll(ParseJob *j, int *exitcode) {
    if (!j->process)
        return false;
    drain(j);
    if (!SDL_WaitProcess(j->process, false, exitcode))
        return false;
    drain(j);
    SDL_DestroyProcess(j->process);
    j->process = NULL;
    j->output = NULL;
    return true;
}
void parse_job_cancel(ParseJob *j) {
    if (j->process)
        SDL_KillProcess(j->process, true);
}
void parse_job_destroy(ParseJob *j) {
    if (j->process) {
        SDL_KillProcess(j->process, true);
        SDL_WaitProcess(j->process, true, NULL);
        SDL_DestroyProcess(j->process);
    }
    parse_string_destroy(&j->bytes);
    *j = (ParseJob){0};
}
ParseStatus parse_job_output(ParseJob *j, ParseString *out) {
    ParseString clean = {0};
    ParseStatus r = PARSE_OK;
    for (size_t i = 0; !r && i < j->bytes.len;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n =
            utf8proc_iterate((const utf8proc_uint8_t *)j->bytes.data + i,
                             (utf8proc_ssize_t)(j->bytes.len - i > 4 ? 4 : j->bytes.len - i), &cp);
        if (n <= 0 || !cp) {
            r = parse_string_append(&clean, "?", 1);
            i++;
        } else {
            r = parse_string_append(&clean, j->bytes.data + i, (size_t)n);
            i += (size_t)n;
        }
    }
    if (!r && j->truncated)
        r = parse_string_append(&clean, "\n[output truncated]\n", 20);
    if (r) {
        parse_string_destroy(&clean);
        return r;
    }
    parse_string_destroy(out);
    *out = clean;
    return PARSE_OK;
}
static void entry_free(ParseDirectoryEntry *e) {
    parse_string_destroy(&e->path);
    parse_string_destroy(&e->name);
}
void parse_directory_destroy(ParseDirectory *d) {
    for (size_t i = 0; i < d->entries.len; i++)
        entry_free(parse_vector_at(&d->entries, i));
    parse_vector_destroy(&d->entries);
    parse_string_destroy(&d->path);
    d->buffer = NULL;
}
static SDL_EnumerationResult SDLCALL collect(void *userdata, const char *dirname,
                                             const char *filename) {
    ParseDirectory *d = userdata;
    ParseDirectoryEntry e = {0};
    ParseStatus r = parse_string_append(&e.name, filename, strlen(filename));
    if (!r)
        r = parse_string_append(&e.path, dirname, strlen(dirname));
    if (!r && e.path.len && e.path.data[e.path.len - 1] != '/' &&
        e.path.data[e.path.len - 1] != '\\')
        r = parse_string_append(&e.path, "/", 1);
    if (!r)
        r = parse_string_append(&e.path, filename, strlen(filename));
    SDL_PathInfo info;
    if (!r && SDL_GetPathInfo(e.path.data, &info))
        e.type = info.type;
    if (!r)
        r = parse_vector_push(&d->entries, &e);
    if (r) {
        entry_free(&e);
        return SDL_ENUM_FAILURE;
    }
    return SDL_ENUM_CONTINUE;
}
static int compare(const void *a, const void *b) {
    const ParseDirectoryEntry *x = a, *y = b;
    if (x->type == SDL_PATHTYPE_DIRECTORY && y->type != SDL_PATHTYPE_DIRECTORY)
        return -1;
    if (y->type == SDL_PATHTYPE_DIRECTORY && x->type != SDL_PATHTYPE_DIRECTORY)
        return 1;
    return strcmp(x->name.data, y->name.data);
}
ParseStatus parse_directory_open(ParseDirectory *d, ParseEditor *e, const char *path) {
    if (!path || !*path)
        return PARSE_INVALID;
    ParseDirectory t = {0};
    parse_vector_init(&t.entries, sizeof(ParseDirectoryEntry));
    ParseStatus r = parse_string_set(&t.path, path, strlen(path));
    if (!r && !SDL_EnumerateDirectory(path, collect, &t))
        r = PARSE_IO;
    if (r) {
        parse_directory_destroy(&t);
        return r;
    }
    qsort(t.entries.data, t.entries.len, sizeof(ParseDirectoryEntry), compare);
    ParseString text = {0};
    r = parse_string_append(&text, "Directory: ", 11);
    if (!r)
        r = parse_string_append(&text, path, strlen(path));
    if (!r)
        r = parse_string_append(&text, "\n", 1);
    for (size_t i = 0; !r && i < t.entries.len; i++) {
        ParseDirectoryEntry *v = parse_vector_at(&t.entries, i);
        r = parse_string_append(&text, v->type == SDL_PATHTYPE_DIRECTORY ? "[D] " : "[F] ", 4);
        for (size_t k = 0; !r && k < v->name.len; k++) {
            char c = v->name.data[k];
            if (c == '\n' || c == '\r' || c == '\t')
                c = '?';
            r = parse_string_append(&text, &c, 1);
        }
        if (!r)
            r = parse_string_append(&text, "\n", 1);
    }
    if (!r && !parse_utf8_valid(text.data, text.len))
        r = PARSE_UNSUPPORTED;
    if (!r)
        r = parse_editor_new(e, NULL);
    if (!r) {
        t.buffer = parse_editor_view(e)->buffer;
        r = parse_buffer_generate(t.buffer, "*directory*", text.data, text.len);
    }
    parse_string_destroy(&text);
    if (r) {
        parse_directory_destroy(&t);
        return r;
    }
    parse_directory_destroy(d);
    *d = t;
    return PARSE_OK;
}
const ParseDirectoryEntry *parse_directory_entry(ParseDirectory *d, size_t line) {
    return line ? parse_vector_at(&d->entries, line - 1) : NULL;
}
