#ifndef PARSE_PACKAGE_STORE_H
#define PARSE_PACKAGE_STORE_H
#include "repository.h"
/* The caller owns the private store directory and trusts the supplied Ed25519 key. */
ParseStatus pkg_transaction(const char *store, const char *base, const char *key,
                            const char *action, const char *name, ParseString *output);
#endif
