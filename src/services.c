#include "parse/services.h"
#include "parse/platform.h"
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
    if (t.entries.len > 1)
        qsort(t.entries.data, t.entries.len, sizeof(ParseDirectoryEntry), compare);
    ParseString text = {0};
    r = parse_string_append(&text, "Directory: ", 11);
    if (!r)
        r = parse_string_append(&text, path, strlen(path));
    if (!r)
        for (size_t i = 0; i < text.len; i++)
            if (text.data[i] == '\n' || text.data[i] == '\r')
                text.data[i] = '?';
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
    if (!r && !d->buffer)
        r = parse_editor_new(e, NULL);
    if (!r) {
        t.buffer = d->buffer ? d->buffer : parse_editor_view(e)->buffer;
        size_t row = t.entries.len ? 1 : 0;
        ParseView *view = parse_editor_view(e);
        if (d->buffer && view->buffer == d->buffer && !strcmp(path, d->path.data)) {
            size_t current = parse_buffer_line_at(d->buffer, view->cursor);
            const ParseDirectoryEntry *selected = parse_directory_entry(d, current);
            row = current < t.entries.len ? current : t.entries.len;
            for (size_t i = 0; selected && i < t.entries.len; i++) {
                const ParseDirectoryEntry *item = parse_vector_at(&t.entries, i);
                if (!strcmp(item->name.data, selected->name.data)) {
                    row = i + 1;
                    break;
                }
            }
        }
        r = parse_buffer_generate(t.buffer, "*directory*", text.data, text.len);
        if (!r) {
            for (int i = 0; i < e->view_count; i++)
                if (e->views[i].buffer == t.buffer || i == e->active)
                    e->views[i] = (ParseView){.buffer = t.buffer,
                                              .cursor = parse_buffer_line_start(t.buffer, row)};
        }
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

typedef struct {
    ParseString source, destination;
    bool directory;
} CopyItem;
typedef struct {
    ParseVector items;
    const char *source, *destination;
    size_t depth, path_bytes;
    ParseStatus result;
} CopyPlan;
static ParseStatus schedule_copy(CopyPlan *plan, const char *source, const char *destination,
                                 const char *name);
static SDL_EnumerationResult SDLCALL schedule_child(void *data, const char *parent,
                                                    const char *name) {
    (void)parent;
    CopyPlan *plan = data;
    if (!strcmp(name, ".") || !strcmp(name, ".."))
        return SDL_ENUM_CONTINUE;
    plan->result = schedule_copy(plan, plan->source, plan->destination, name);
    return plan->result ? SDL_ENUM_FAILURE : SDL_ENUM_CONTINUE;
}
static ParseStatus copy_path(ParseString *out, const char *base, const char *name) {
    ParseStatus r = parse_string_set(out, base, strlen(base));
    if (r || !name)
        return r;
    if (out->data[out->len - 1] != '/')
        r = parse_string_append(out, "/", 1);
    return r ? r : parse_string_append(out, name, strlen(name));
}
static ParseStatus schedule_copy(CopyPlan *plan, const char *source, const char *destination,
                                 const char *name) {
    if (plan->depth >= 64 || plan->items.len >= 10000)
        return PARSE_UNSUPPORTED;
    CopyItem item = {0};
    ParseStatus r = copy_path(&item.source, source, name);
    if (!r)
        r = copy_path(&item.destination, destination, name);
    if (!r && (item.source.len > 32768 || item.destination.len > 32768 ||
               (plan->path_bytes += item.source.len + item.destination.len) > 4 * 1024 * 1024))
        r = PARSE_UNSUPPORTED;
    if (!r)
        r = parse_path_kind(item.source.data, &item.directory);
    if (!r)
        r = parse_vector_push(&plan->items, &item);
    if (r) {
        parse_string_destroy(&item.source);
        parse_string_destroy(&item.destination);
        return r;
    }
    if (item.directory) {
        const char *old_source = plan->source, *old_destination = plan->destination;
        plan->source = item.source.data;
        plan->destination = item.destination.data;
        plan->depth++;
        if (!SDL_EnumerateDirectory(item.source.data, schedule_child, plan))
            r = plan->result ? plan->result : PARSE_IO;
        plan->depth--;
        plan->source = old_source;
        plan->destination = old_destination;
    }
    return r;
}
ParseStatus parse_directory_copy(const char *source, const char *destination) {
    if (!source || !*source || !destination || !*destination)
        return PARSE_INVALID;
    CopyPlan plan = {0};
    parse_vector_init(&plan.items, sizeof(CopyItem));
    /* Enumerate everything before creating any destination. Never recurse into output. */
    ParseStatus r = schedule_copy(&plan, source, destination, NULL);
    for (size_t i = 0; i < plan.items.len; i++) {
        CopyItem *item = parse_vector_at(&plan.items, i);
        if (!r)
            r = item->directory ? parse_make_dir_exclusive(item->destination.data)
                                : parse_copy_exclusive(item->source.data, item->destination.data);
        parse_string_destroy(&item->source);
        parse_string_destroy(&item->destination);
    }
    parse_vector_destroy(&plan.items);
    return r;
}
