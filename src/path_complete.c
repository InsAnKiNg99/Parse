#include "path_complete.h"
#include "parse/buffer.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

static bool separator(char c) {
#ifdef _WIN32
    if (c == '\\')
        return true;
#endif
    return c == '/';
}

static size_t leaf_at(const char *s, size_t n) {
    while (n && !separator(s[n - 1]))
        n--;
    return n;
}

static ParseStatus slash(ParseString *path) {
    if (!path->len || separator(path->data[path->len - 1]))
        return PARSE_OK;
#ifdef _WIN32
    if (strchr(path->data, '\\'))
        return parse_string_append(path, "\\", 1);
#endif
    return parse_string_append(path, "/", 1);
}

static bool rooted(const char *path) {
#ifdef _WIN32
    if (path[0] && path[1] == ':')
        return true;
#endif
    return separator(path[0]);
}

ParseStatus path_resolve(ParseString *out, const char *input, const char *file,
                         const char *directory) {
    ParseString path = {0};
    ParseStatus r = PARSE_OK;
    if (!input)
        input = "";
    if (input[0] == '~' && (!input[1] || separator(input[1]))) {
        const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        if (!home)
            return PARSE_IO;
        r = parse_string_append(&path, home, strlen(home));
        input += input[1] ? 2 : 1;
    } else if (!rooted(input)) {
        bool use_directory = directory && *directory;
        const char *base = use_directory ? directory : file ? file : "";
        size_t len = strlen(base);
        if (!use_directory)
            len = leaf_at(base, len);
        if (!len || !rooted(base)) {
            char *cwd = SDL_GetCurrentDirectory();
            if (!cwd)
                return PARSE_IO;
            r = parse_string_append(&path, cwd, strlen(cwd));
            SDL_free(cwd);
            if (!r)
                r = slash(&path);
        }
        if (!r && len)
            r = parse_string_append(&path, base, len);
    }
    if (!r)
        r = slash(&path);
    if (!r)
        r = parse_string_append(&path, input, strlen(input));
#ifdef _WIN32
    if (!r && path.len == 2 && path.data[1] == ':')
        r = slash(&path);
#endif
    if (r)
        parse_string_destroy(&path);
    else {
        parse_string_destroy(out);
        *out = path;
    }
    return r;
}

void path_parent(ParseString *path) {
    size_t n = path->len;
    if (!n)
        return;
    if (separator(path->data[n - 1]))
        n--;
    size_t start = leaf_at(path->data, n);
    if (!start && separator(path->data[0]))
        return;
#ifdef _WIN32
    if (start < 3 && path->len >= 3 && path->data[1] == ':')
        return;
#endif
    path->data[start] = 0;
    path->len = start;
}

void path_clear(PathMatches *m) {
    for (size_t i = 0; i < m->names.len; i++)
        parse_string_destroy(parse_vector_at(&m->names, i));
    parse_vector_destroy(&m->names);
    *m = (PathMatches){0};
}

const char *path_choice(PathMatches *m, size_t index) {
    ParseString *name = parse_vector_at(&m->names, index);
    return name ? name->data : NULL;
}

typedef struct {
    PathMatches *m;
    const char *prefix;
    size_t n;
    ParseStatus error;
    ParseString scratch;
} Scan;

static SDL_EnumerationResult SDLCALL collect_match(void *data, const char *dir, const char *name) {
    Scan *s = data;
    if (!*name || (*name == '.' && *s->prefix != '.') || !strcmp(name, ".") || !strcmp(name, ".."))
        return SDL_ENUM_CONTINUE;
#ifdef _WIN32
    if (SDL_strncasecmp(name, s->prefix, s->n))
#else
    if (strncmp(name, s->prefix, s->n))
#endif
        return SDL_ENUM_CONTINUE;
    size_t len = strlen(name);
    if (!parse_utf8_valid(name, len) || strpbrk(name, "\r\n"))
        return SDL_ENUM_CONTINUE;
    /* Don't silently choose a file from a truncated list. */
    if (s->m->names.len == 4096) {
        s->error = PARSE_CONFLICT;
        return SDL_ENUM_SUCCESS;
    }
    ParseString item = {0};
    ParseStatus r = parse_string_append(&item, name, len);
    ParseString *full = &s->scratch;
    if (!r && !full->len)
        r = parse_string_append(full, dir, strlen(dir));
    if (!r)
        r = slash(full);
    size_t base = full->len;
    if (!r)
        r = parse_string_append(full, name, len);
    SDL_PathInfo info;
    if (!r && SDL_GetPathInfo(full->data, &info) && info.type == SDL_PATHTYPE_DIRECTORY)
        r = slash(&item);
    full->len = base;
    if (full->data)
        full->data[base] = 0;
    if (!r)
        r = parse_vector_push(&s->m->names, &item);
    if (r) {
        parse_string_destroy(&item);
        s->error = r;
        return SDL_ENUM_FAILURE;
    }
    return SDL_ENUM_CONTINUE;
}

static int compare_names(const void *a, const void *b) {
    const ParseString *x = a, *y = b;
    bool xd = separator(x->data[x->len - 1]), yd = separator(y->data[y->len - 1]);
    if (xd != yd)
        return xd ? -1 : 1;
    return strcmp(x->data, y->data);
}

static ParseStatus replace_leaf(PathMatches *m, ParseString *path, const char *name, size_t n) {
    if (m->leaf > path->len)
        return PARSE_INVALID;
    ParseString next = {0};
    ParseStatus r = parse_string_append(&next, path->data, m->leaf);
    if (!r)
        r = parse_string_append(&next, name, n);
    if (r)
        parse_string_destroy(&next);
    else {
        parse_string_destroy(path);
        *path = next;
    }
    return r;
}

ParseStatus path_pick(PathMatches *m, ParseString *path) {
    const char *name = path_choice(m, m->selected);
    ParseStatus r = name ? replace_leaf(m, path, name, strlen(name)) : PARSE_NOTFOUND;
    path_clear(m);
    return r;
}

ParseStatus path_complete(PathMatches *m, ParseString *path) {
    path_clear(m);
    if (!path->len)
        return PARSE_INVALID;
    SDL_PathInfo info;
    if (!separator(path->data[path->len - 1]) && SDL_GetPathInfo(path->data, &info) &&
        info.type == SDL_PATHTYPE_DIRECTORY)
        return slash(path);
    m->leaf = leaf_at(path->data, path->len);
    ParseString dir = {0};
    ParseStatus r = m->leaf ? parse_string_append(&dir, path->data, m->leaf)
                            : parse_string_append(&dir, ".", 1);
    parse_vector_init(&m->names, sizeof(ParseString));
    Scan s = {.m = m, .prefix = path->data + m->leaf, .n = path->len - m->leaf};
    if (!r && !SDL_EnumerateDirectory(dir.data, collect_match, &s))
        r = PARSE_IO;
    parse_string_destroy(&dir);
    parse_string_destroy(&s.scratch);
    if (s.error)
        r = s.error;
    if (!r && !m->names.len)
        r = PARSE_NOTFOUND;
    if (!r && s.n && m->names.len == 1)
        return path_pick(m, path);
    if (!r) {
        qsort(m->names.data, m->names.len, sizeof(ParseString), compare_names);
        const char *first = path_choice(m, 0);
        size_t common = strlen(first);
        for (size_t i = 1; i < m->names.len && common > s.n; i++) {
            const char *name = path_choice(m, i);
            size_t j = 0;
            while (j < common && first[j] == name[j])
                j++;
            common = j;
        }
        while (common > s.n && ((unsigned char)first[common] & 0xc0) == 0x80)
            common--;
        if (s.n && common > s.n)
            r = replace_leaf(m, path, first, common);
    }
    if (r)
        path_clear(m);
    return r;
}
