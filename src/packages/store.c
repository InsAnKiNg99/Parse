#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "parse/platform.h"
#include "tomlc17.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/file.h>
#endif

enum { MAX_ROOTS = 128, STORE_LIMIT = 64 * 1024 * 1024 };
typedef struct {
    char index[65];
    char roots[MAX_ROOTS][101];
    size_t count;
    /* Row IDs refer to an immutable, hash-pinned index. */
    size_t rows[MAX_ROOTS], selected;
} Snapshot;
typedef struct {
    int64_t sequence;
    char newest[65];
    Snapshot active, previous;
    bool has_previous;
} State;

static bool package_name(const char *s) {
    return s && *s && strlen(s) <= 100 &&
           strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(s);
}
static bool path_for(char path[4096], const char *dir, const char *id, const char *suffix) {
    int n = snprintf(path, 4096, "%s/%s%s", dir, id, suffix);
    return n > 0 && n < 4096;
}
static bool lock_store(FILE *f) {
#ifdef _WIN32
    OVERLAPPED o = {0};
    return LockFileEx((HANDLE)_get_osfhandle(_fileno(f)),
                      LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &o) != 0;
#else
    return flock(fileno(f), LOCK_EX | LOCK_NB) == 0;
#endif
}
static bool parse_snapshot(toml_datum_t table, Snapshot *s) {
    if (table.type != TOML_TABLE)
        return false;
    toml_datum_t h = toml_get(table, "index"), a = toml_get(table, "roots");
    if (h.type != TOML_STRING || h.u.str.len != 64 || !pkg_hex(h.u.s, 32) || a.type != TOML_ARRAY ||
        a.u.arr.size < 0 || a.u.arr.size > MAX_ROOTS)
        return false;
    toml_datum_t rows = toml_get(table, "rows");
    if (rows.type != TOML_ARRAY || rows.u.arr.size < 0 || rows.u.arr.size > MAX_ROOTS)
        return false;
    for (int i = 0; i < rows.u.arr.size; i++) {
        toml_datum_t row = rows.u.arr.elem[i];
        if (row.type != TOML_INT64 || row.u.int64 < 0 || row.u.int64 >= 4096)
            return false;
        s->rows[s->selected++] = (size_t)row.u.int64;
    }
    memcpy(s->index, h.u.s, 65);
    for (int i = 0; i < a.u.arr.size; i++) {
        toml_datum_t item = a.u.arr.elem[i];
        if (item.type != TOML_STRING || !package_name(item.u.s) ||
            (size_t)item.u.str.len != strlen(item.u.s))
            return false;
        strcpy(s->roots[s->count++], item.u.s);
    }
    return true;
}
static ParseStatus read_state(const char *path, const char *key, State *s) {
    ParseString data = {0};
    ParseStatus r = pkg_read(path, 65536, &data);
    if (r || !data.len) {
        parse_string_destroy(&data);
        return r ? r : PARSE_INVALID;
    }
    toml_result_t t = toml_parse(data.data, (int)data.len);
    r = PARSE_INVALID;
    if (t.ok) {
        toml_datum_t k = toml_get(t.toptab, "key"), seq = toml_get(t.toptab, "sequence"),
                     h = toml_get(t.toptab, "newest"), prev = toml_get(t.toptab, "previous");
        if (k.type == TOML_STRING && k.u.str.len == 64 && !strcmp(k.u.s, key) &&
            seq.type == TOML_INT64 && seq.u.int64 > 0 && h.type == TOML_STRING &&
            h.u.str.len == 64 && pkg_hex(h.u.s, 32) &&
            parse_snapshot(toml_get(t.toptab, "active"), &s->active)) {
            s->sequence = seq.u.int64;
            memcpy(s->newest, h.u.s, 65);
            s->has_previous = prev.type != TOML_UNKNOWN;
            if (!s->has_previous || parse_snapshot(prev, &s->previous))
                r = PARSE_OK;
        }
    }
    toml_free(t);
    parse_string_destroy(&data);
    return r;
}
static ParseStatus add_snapshot(ParseString *data, const Snapshot *s, const char *section) {
    char line[256];
    int n = snprintf(line, sizeof line, "\n[%s]\nindex = '%s'\nroots = [", section, s->index);
    ParseStatus r = parse_string_append(data, line, (size_t)n);
    for (size_t i = 0; !r && i < s->count; i++) {
        n = snprintf(line, sizeof line, "%s'%s'", i ? ", " : "", s->roots[i]);
        r = parse_string_append(data, line, (size_t)n);
    }
    if (!r)
        r = parse_string_append(data, "]\nrows = [", 10);
    for (size_t i = 0; !r && i < s->selected; i++) {
        n = snprintf(line, sizeof line, "%s%zu", i ? ", " : "", s->rows[i]);
        r = parse_string_append(data, line, (size_t)n);
    }
    return r ? r : parse_string_append(data, "]\n", 2);
}
static ParseStatus write_state(const char *path, const char *key, const State *s) {
    ParseString data = {0};
    char header[256];
    int n = snprintf(header, sizeof header, "key = '%s'\nsequence = %" PRId64 "\nnewest = '%s'\n",
                     key, s->sequence, s->newest);
    ParseStatus r = parse_string_append(&data, header, (size_t)n);
    if (!r)
        r = add_snapshot(&data, &s->active, "active");
    if (!r && s->has_previous)
        r = add_snapshot(&data, &s->previous, "previous");
    if (!r)
        r = parse_write_file(path, data.data, data.len);
    parse_string_destroy(&data);
    return r;
}
static ParseStatus get_index(const char *dir, const char *base, const char *key, State *s,
                             bool refresh, ParseRepository *repo) {
    ParseString text = {0}, sig = {0};
    char index_path[4096], sig_path[4096], hash[65];
    ParseStatus r = PARSE_OK;
    if (refresh) {
        r = pkg_fetch(base, "index.toml", INDEX_LIMIT, &text);
        if (!r)
            r = pkg_fetch(base, "index.toml.sig", 64, &sig);
    } else {
        if (!path_for(index_path, dir, s->active.index, ".toml") ||
            !path_for(sig_path, dir, s->active.index, ".sig"))
            return PARSE_INVALID;
        r = pkg_read(index_path, INDEX_LIMIT, &text);
        if (!r)
            r = pkg_read(sig_path, 64, &sig);
    }
    if (!r)
        r = pkg_verify(repo, &text, &sig, key);
    if (r)
        goto done;
    pkg_hash(&text, hash);
    if (!refresh) {
        if (strcmp(hash, s->active.index))
            r = PARSE_CONFLICT;
        goto done;
    }
    if (repo->sequence < s->sequence ||
        (repo->sequence == s->sequence && strcmp(s->newest, hash))) {
        r = PARSE_CONFLICT;
        goto done;
    }
    if (!path_for(index_path, dir, hash, ".toml") || !path_for(sig_path, dir, hash, ".sig")) {
        r = PARSE_INVALID;
        goto done;
    }
    r = parse_write_file(index_path, text.data, text.len);
    if (!r)
        r = parse_write_file(sig_path, sig.data, sig.len);
    if (!r) {
        s->sequence = repo->sequence;
        memcpy(s->newest, hash, 65);
        memcpy(s->active.index, hash, 65);
    }
done:
    parse_string_destroy(&text);
    parse_string_destroy(&sig);
    return r;
}
static ParseStatus fetch_package(const char *dir, const char *base, const ParsePackage *p,
                                 const char *digest, bool online, size_t *remaining,
                                 ParseString *script) {
    char cache[4096], file[260];
    ParseString zip = {0};
    if (!path_for(cache, dir, digest, ".zip"))
        return PARSE_INVALID;
    size_t cap = *remaining < ZIP_LIMIT ? *remaining : ZIP_LIMIT;
    ParseStatus r = pkg_read(cache, cap, &zip);
    if (!r)
        r = pkg_unpack(&zip, digest, script);
    if (r && online) {
        parse_string_destroy(&zip);
        snprintf(file, sizeof file, "packages/%s/%u.%u.%u.zip", p->name, p->version.major,
                 p->version.minor, p->version.patch);
        r = pkg_fetch(base, file, cap, &zip);
        if (!r)
            r = pkg_unpack(&zip, digest, script);
        if (!r)
            r = parse_write_file(cache, zip.data, zip.len);
    }
    if (!r)
        *remaining -= zip.len;
    parse_string_destroy(&zip);
    return r;
}
static bool root_index(const Snapshot *s, const char *name, size_t *index) {
    for (size_t i = 0; i < s->count; i++)
        if (!strcmp(s->roots[i], name)) {
            *index = i;
            return true;
        }
    return false;
}
static ParseStatus transact(const char *dir, const char *lock, const char *base, const char *key,
                            const char *action, const char *name, ParseString *output) {
    bool install = !strcmp(action, "install"), update = !strcmp(action, "update"),
         remove_root = !strcmp(action, "remove"), rollback = !strcmp(action, "rollback"),
         list = !strcmp(action, "list"), show = !strcmp(action, "show");
    if (!(install || update || remove_root || rollback || list || show))
        return PARSE_INVALID;
    if ((install || remove_root || show) ? !package_name(name) : name != NULL)
        return PARSE_INVALID;
    State state = {0};
    ParseStatus r = read_state(lock, key, &state);
    if (r == PARSE_NOTFOUND && install)
        r = PARSE_OK;
    if (r)
        return r;
    Snapshot old = state.active;
    size_t index = 0;
    if (rollback) {
        if (!state.has_previous)
            return PARSE_NOTFOUND;
        state.active = state.previous;
    } else if (install && !root_index(&state.active, name, &index)) {
        if (state.active.count >= MAX_ROOTS)
            return PARSE_UNSUPPORTED;
        strcpy(state.active.roots[state.active.count++], name);
    } else if (remove_root) {
        if (!root_index(&state.active, name, &index))
            return PARSE_NOTFOUND;
        state.active.count--;
        memmove(state.active.roots + index, state.active.roots + index + 1,
                (state.active.count - index) * sizeof state.active.roots[0]);
    }
    ParseRepository repo = {0};
    ParseVector plan;
    parse_vector_init(&plan, sizeof(ParsePackage *));
    ParseString report = {0};
    r = get_index(dir, base, key, &state, install || update, &repo);
    if (r)
        goto done;
    ParseRequirement roots[MAX_ROOTS] = {0};
    for (size_t i = 0; i < state.active.count; i++)
        roots[i].name = state.active.roots[i];
    /* Removing a constraint offline must never upgrade another package. */
    const bool refresh = install || update;
    ParsePackage pinned[MAX_ROOTS];
    const ParsePackage *catalogue = repo.catalogue.data;
    size_t count = repo.catalogue.len;
    if (!refresh) {
        count = state.active.selected;
        for (size_t i = 0; i < count; i++) {
            size_t row = state.active.rows[i];
            if (row >= repo.catalogue.len) {
                r = PARSE_INVALID;
                goto done;
            }
            pinned[i] = catalogue[row];
        }
        catalogue = pinned;
    }
    r = parse_package_resolve(catalogue, count, roots, state.active.count, &plan);
    if (!r && (plan.len > MAX_ROOTS || (!refresh && !remove_root && plan.len != count)))
        r = PARSE_INVALID;
    if (r)
        goto done;
    size_t rows[MAX_ROOTS] = {0};
    size_t total = STORE_LIMIT;
    bool found = false;
    for (size_t i = 0; !r && i < plan.len; i++) {
        const ParsePackage *p = *(const ParsePackage **)parse_vector_at(&plan, i);
        size_t pos = (size_t)(p - catalogue);
        if (!refresh)
            pos = state.active.rows[pos];
        rows[i] = pos;
        ParseString script = {0};
        r = fetch_package(dir, base, p, repo.digests[pos], install || update, &total, &script);
        if (!r && show && !strcmp(p->name, name)) {
            found = true;
            r = parse_string_set(&report, script.data, script.len);
        }
        if (!r && !show) {
            char line[192];
            int n = snprintf(line, sizeof line, "%s %u.%u.%u%s\n", p->name, p->version.major,
                             p->version.minor, p->version.patch,
                             root_index(&state.active, p->name, &index) ? "" : " (dependency)");
            r = parse_string_append(&report, line, (size_t)n);
        }
        parse_string_destroy(&script);
    }
    state.active.selected = plan.len;
    memcpy(state.active.rows, rows, sizeof rows);
    if (!r && show && !found)
        r = PARSE_NOTFOUND;
    if (!r && !show && !report.len)
        r = parse_string_append(&report, "No packages installed.\n", 23);
    if (!r && !list && !show && memcmp(&old, &state.active, sizeof old) != 0) {
        if (old.index[0]) {
            state.previous = old;
            state.has_previous = true;
        }
        r = write_state(lock, key, &state);
    }
    if (!r) {
        parse_string_destroy(output);
        *output = report;
        report = (ParseString){0};
    }
done:
    parse_string_destroy(&report);
    parse_vector_destroy(&plan);
    pkg_repository_destroy(&repo);
    return r;
}
ParseStatus pkg_transaction(const char *dir, const char *base, const char *key, const char *action,
                            const char *name, ParseString *output) {
    if (!dir || !*dir || !pkg_hex(key, 32) || !action || !output)
        return PARSE_INVALID;
    char lock[4096], guard[4096];
    if (!path_for(lock, dir, "packages.lock", ".toml") || !path_for(guard, dir, ".parse", ".guard"))
        return PARSE_INVALID;
    FILE *f = parse_fopen(guard, "ab");
    if (!f)
        return PARSE_IO;
    ParseStatus r =
        lock_store(f) ? transact(dir, lock, base, key, action, name, output) : PARSE_CONFLICT;
    fclose(f);
    return r;
}
