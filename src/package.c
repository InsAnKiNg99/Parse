#include "parse/package.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
int parse_version_compare(ParseVersion a, ParseVersion b) {
    if (a.major != b.major)
        return a.major > b.major ? 1 : -1;
    if (a.minor != b.minor)
        return a.minor > b.minor ? 1 : -1;
    if (a.patch != b.patch)
        return a.patch > b.patch ? 1 : -1;
    return 0;
}
ParseStatus parse_version_parse(const char *s, ParseVersion *v) {
    unsigned nums[3] = {0};
    if (!s || !v)
        return PARSE_INVALID;
    for (int i = 0; i < 3; i++) {
        if (*s < '0' || *s > '9')
            return PARSE_INVALID;
        if (*s == '0' && s[1] >= '0' && s[1] <= '9')
            return PARSE_INVALID;
        while (*s >= '0' && *s <= '9') {
            unsigned d = (unsigned)(*s++ - '0');
            if (nums[i] > (UINT_MAX - d) / 10)
                return PARSE_INVALID;
            nums[i] = nums[i] * 10 + d;
        }
        if (i < 2 && *s++ != '.')
            return PARSE_INVALID;
    }
    if (*s)
        return PARSE_INVALID;
    *v = (ParseVersion){nums[0], nums[1], nums[2]};
    return PARSE_OK;
}
static bool fits(const ParsePackage *p, const ParseRequirement *r) {
    return !strcmp(p->name, r->name) && parse_version_compare(p->version, r->minimum) >= 0 &&
           (!r->has_maximum || parse_version_compare(p->version, r->maximum) < 0);
}
enum { MAX_SELECTED = 128, MAX_REQUIREMENTS = 512, MAX_ATTEMPTS = 20000 };
typedef struct {
    const ParsePackage *const *catalogue;
    size_t count;
    const ParsePackage *chosen[MAX_SELECTED], *order[MAX_SELECTED];
    ParseRequirement pending[MAX_REQUIREMENTS];
    size_t selected, ordered, attempts;
    unsigned char mark[MAX_SELECTED];
} Solver;
static int lookup(Solver *s, const char *name) {
    for (size_t i = 0; i < s->selected; i++)
        if (!strcmp(s->chosen[i]->name, name))
            return (int)i;
    return -1;
}
static bool visit(Solver *s, size_t i) {
    if (s->mark[i] == 2)
        return true;
    if (s->mark[i] == 1)
        return false;
    s->mark[i] = 1;
    const ParsePackage *p = s->chosen[i];
    for (size_t j = 0; j < p->dependency_count; j++) {
        int k = lookup(s, p->dependencies[j].name);
        if (k < 0 || !visit(s, (size_t)k))
            return false;
    }
    s->mark[i] = 2;
    s->order[s->ordered++] = p;
    return true;
}
static bool solve(Solver *s, size_t at, size_t len) {
    if (++s->attempts > MAX_ATTEMPTS)
        return false;
    if (at == len) {
        s->ordered = 0;
        memset(s->mark, 0, sizeof s->mark);
        for (size_t i = 0; i < s->selected; i++)
            if (!visit(s, i))
                return false;
        return true;
    }
    ParseRequirement r = s->pending[at];
    int k = lookup(s, r.name);
    if (k >= 0)
        return fits(s->chosen[k], &r) && solve(s, at + 1, len);
    if (s->selected >= MAX_SELECTED)
        return false;
    for (size_t i = 0; i < s->count; i++) {
        const ParsePackage *p = s->catalogue[i];
        if (!fits(p, &r) || p->dependency_count > MAX_REQUIREMENTS - len)
            continue;
        s->chosen[s->selected++] = p;
        for (size_t j = 0; j < p->dependency_count; j++)
            s->pending[len + j] = p->dependencies[j];
        if (solve(s, at + 1, len + p->dependency_count))
            return true;
        s->selected--;
    }
    return false;
}
static int newest(const void *a, const void *b) {
    const ParsePackage *x = *(const ParsePackage *const *)a, *y = *(const ParsePackage *const *)b;
    int name = strcmp(x->name, y->name);
    return name ? name : -parse_version_compare(x->version, y->version);
}
ParseStatus parse_package_resolve(const ParsePackage *catalogue, size_t count,
                                  const ParseRequirement *roots, size_t root_count,
                                  ParseVector *out) {
    if ((!catalogue && count) || (!roots && root_count) || !out ||
        out->item_size != sizeof(ParsePackage *) || root_count > MAX_REQUIREMENTS)
        return PARSE_INVALID;
    for (size_t i = 0; i < root_count; i++)
        if (!roots[i].name)
            return PARSE_INVALID;
    size_t bytes;
    if (!parse_mul_size(count, sizeof(ParsePackage *), &bytes))
        return PARSE_NOMEM;
    const ParsePackage **sorted = parse_alloc(bytes);
    if (!sorted)
        return PARSE_NOMEM;
    for (size_t i = 0; i < count; i++) {
        const ParsePackage *p = &catalogue[i];
        if (!p->name || (!p->dependencies && p->dependency_count)) {
            parse_free(sorted);
            return PARSE_INVALID;
        }
        for (size_t j = 0; j < p->dependency_count; j++)
            if (!p->dependencies[j].name) {
                parse_free(sorted);
                return PARSE_INVALID;
            }
        sorted[i] = p;
    }
    qsort(sorted, count, sizeof *sorted, newest);
    Solver *s = parse_alloc(sizeof *s);
    if (!s) {
        parse_free(sorted);
        return PARSE_NOMEM;
    }
    memset(s, 0, sizeof *s);
    s->catalogue = sorted;
    s->count = count;
    for (size_t i = 0; i < root_count; i++)
        s->pending[i] = roots[i];
    ParseStatus r = solve(s, 0, root_count) ? PARSE_OK : PARSE_CONFLICT;
    ParseVector temp;
    parse_vector_init(&temp, sizeof(ParsePackage *));
    for (size_t i = 0; !r && i < s->ordered; i++)
        r = parse_vector_push(&temp, &s->order[i]);
    if (!r) {
        parse_vector_destroy(out);
        *out = temp;
    } else
        parse_vector_destroy(&temp);
    parse_free(s);
    parse_free(sorted);
    return r;
}
