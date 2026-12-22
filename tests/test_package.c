#include "parse/package.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseVersion v;
    CHECK(parse_version_parse("1.2.3", &v) == PARSE_OK && v.patch == 3);
    CHECK(parse_version_parse("01.2.3", &v) == PARSE_INVALID);
    ParseRequirement low = {"dep", {1, 0, 0}, {2, 0, 0}, true},
                     high = {"dep", {2, 0, 0}, {3, 0, 0}, true};
    ParsePackage packages[] = {{"app", {2, 0, 0}, &high, 1},
                               {"app", {1, 0, 0}, &low, 1},
                               {"dep", {2, 0, 0}, NULL, 0},
                               {"dep", {1, 0, 0}, NULL, 0}};
    ParseRequirement roots[] = {{"app", {1, 0, 0}, {0}, false}, low};
    ParseVector plan;
    parse_vector_init(&plan, sizeof(ParsePackage *));
    CHECK(parse_package_resolve(packages, 4, roots, 2, &plan) == PARSE_OK && plan.len == 2);
    const ParsePackage *p = *(const ParsePackage **)parse_vector_at(&plan, 0);
    CHECK(!strcmp(p->name, "dep") && p->version.major == 1);
    p = *(const ParsePackage **)parse_vector_at(&plan, 1);
    CHECK(!strcmp(p->name, "app") && p->version.major == 1);
    ParseRequirement impossible[] = {{"dep", {3, 0, 0}, {0}, false}};
    CHECK(parse_package_resolve(packages, 4, impossible, 1, &plan) == PARSE_CONFLICT &&
          plan.len == 2);
    ParseRequirement a = {"a", {0}, {0}, false}, b = {"b", {0}, {0}, false};
    ParsePackage cycle[] = {{"a", {1, 0, 0}, &b, 1}, {"b", {1, 0, 0}, &a, 1}};
    CHECK(parse_package_resolve(cycle, 2, &a, 1, &plan) == PARSE_CONFLICT);
    parse_vector_destroy(&plan);
    puts("package resolver tests passed");
    return 0;
}
