#include "parse/package.h"
#include "parse/platform.h"
#include "tomlc17.h"
#include <limits.h>
#include <string.h>
static char *copy(const char *s) {
    if (!s)
        return NULL;
    size_t n = strlen(s) + 1;
    char *p = parse_alloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}
static bool valid_name(const char *s) {
    if (!s || !*s || strlen(s) > 100)
        return false;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-'))
            return false;
    return true;
}
static void free_entry(ParsePackage *p) {
    parse_free((void *)p->name);
    for (size_t i = 0; i < p->dependency_count; i++)
        parse_free((void *)p->dependencies[i].name);
    parse_free((void *)p->dependencies);
}
void parse_package_index_destroy(ParseVector *v) {
    for (size_t i = 0; i < v->len; i++)
        free_entry(parse_vector_at(v, i));
    parse_vector_destroy(v);
}
ParseStatus parse_package_index_load(const char *path, ParseVector *catalogue) {
    if (!catalogue || catalogue->item_size != sizeof(ParsePackage))
        return PARSE_INVALID;
    ParseString text = {0};
    ParseStatus r = parse_read_file(path, &text);
    if (r)
        return r;
    r = parse_package_index_parse(text.data, text.len, catalogue);
    parse_string_destroy(&text);
    return r;
}
ParseStatus parse_package_index_parse(const char *data, size_t len, ParseVector *catalogue) {
    if (!data || !catalogue || catalogue->item_size != sizeof(ParsePackage) ||
        len > 4 * 1024 * 1024 || memchr(data, 0, len))
        return PARSE_INVALID;
    ParseStatus r = PARSE_OK;
    toml_result_t t = toml_parse(data, (int)len);
    ParseVector entries;
    parse_vector_init(&entries, sizeof(ParsePackage));
    if (!t.ok)
        r = PARSE_INVALID;
    toml_datum_t array = {0};
    if (!r) {
        array = toml_get(t.toptab, "packages");
        if (array.type != TOML_ARRAY || array.u.arr.size < 0 || array.u.arr.size > 4096)
            r = PARSE_INVALID;
    }
    for (int i = 0; !r && i < array.u.arr.size; i++) {
        toml_datum_t tab = array.u.arr.elem[i];
        if (tab.type != TOML_TABLE) {
            r = PARSE_INVALID;
            break;
        }
        toml_datum_t n = toml_get(tab, "name"), v = toml_get(tab, "version"),
                     d = toml_get(tab, "dependencies");
        ParsePackage p = {0};
        if (n.type != TOML_STRING || (size_t)n.u.str.len != strlen(n.u.s) || !valid_name(n.u.s) ||
            v.type != TOML_STRING || (size_t)v.u.str.len != strlen(v.u.s) ||
            parse_version_parse(v.u.s, &p.version)) {
            r = PARSE_INVALID;
            break;
        }
        p.name = copy(n.u.s);
        if (!p.name) {
            r = PARSE_NOMEM;
            break;
        }
        if (d.type != TOML_UNKNOWN) {
            if (d.type != TOML_ARRAY || d.u.arr.size < 0 || d.u.arr.size > 128)
                r = PARSE_INVALID;
            else if (d.u.arr.size) {
                ParseRequirement *deps = parse_alloc((size_t)d.u.arr.size * sizeof *deps);
                if (!deps)
                    r = PARSE_NOMEM;
                else {
                    memset(deps, 0, (size_t)d.u.arr.size * sizeof *deps);
                    p.dependencies = deps;
                    for (int j = 0; !r && j < d.u.arr.size; j++) {
                        toml_datum_t row = d.u.arr.elem[j];
                        if (row.type != TOML_TABLE) {
                            r = PARSE_INVALID;
                            break;
                        }
                        toml_datum_t dn = toml_get(row, "name"), lo = toml_get(row, "minimum"),
                                     hi = toml_get(row, "maximum");
                        if (dn.type != TOML_STRING || (size_t)dn.u.str.len != strlen(dn.u.s) ||
                            !valid_name(dn.u.s) || lo.type != TOML_STRING ||
                            (size_t)lo.u.str.len != strlen(lo.u.s) ||
                            parse_version_parse(lo.u.s, &deps[j].minimum)) {
                            r = PARSE_INVALID;
                            break;
                        }
                        if (hi.type != TOML_UNKNOWN) {
                            deps[j].has_maximum = true;
                            if (hi.type != TOML_STRING || (size_t)hi.u.str.len != strlen(hi.u.s) ||
                                parse_version_parse(hi.u.s, &deps[j].maximum) ||
                                parse_version_compare(deps[j].minimum, deps[j].maximum) >= 0) {
                                r = PARSE_INVALID;
                                break;
                            }
                        }
                        deps[j].name = copy(dn.u.s);
                        if (!deps[j].name) {
                            r = PARSE_NOMEM;
                            break;
                        }
                        p.dependency_count++;
                    }
                }
            }
        }
        if (!r) {
            for (size_t j = 0; j < entries.len; j++) {
                const ParsePackage *old = parse_vector_at(&entries, j);
                if (!strcmp(old->name, p.name) && !parse_version_compare(old->version, p.version)) {
                    r = PARSE_CONFLICT;
                    break;
                }
            }
        }
        if (!r)
            r = parse_vector_push(&entries, &p);
        if (r)
            free_entry(&p);
    }
    toml_free(t);
    if (r) {
        parse_package_index_destroy(&entries);
        return r;
    }
    parse_package_index_destroy(catalogue);
    *catalogue = entries;
    return PARSE_OK;
}
ParseStatus parse_package_plan(const char *path, const char *name, ParseString *out) {
    if (!valid_name(name) || !out)
        return PARSE_INVALID;
    ParseVector catalogue, plan;
    parse_vector_init(&catalogue, sizeof(ParsePackage));
    parse_vector_init(&plan, sizeof(ParsePackage *));
    ParseStatus r = parse_package_index_load(path, &catalogue);
    ParseRequirement root = {.name = name};
    if (!r)
        r = parse_package_resolve(catalogue.data, catalogue.len, &root, 1, &plan);
    ParseString s = {0};
    for (size_t i = 0; !r && i < plan.len; i++) {
        const ParsePackage *p = *(const ParsePackage **)parse_vector_at(&plan, i);
        char line[200];
        int n = snprintf(line, sizeof line, "%s %u.%u.%u\n", p->name, p->version.major,
                         p->version.minor, p->version.patch);
        if (n < 0 || (size_t)n >= sizeof line)
            r = PARSE_INVALID;
        else
            r = parse_string_append(&s, line, (size_t)n);
    }
    parse_vector_destroy(&plan);
    parse_package_index_destroy(&catalogue);
    if (r)
        parse_string_destroy(&s);
    else {
        parse_string_destroy(out);
        *out = s;
    }
    return r;
}
