#define _POSIX_C_SOURCE 200809L
#include "parse/platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <wchar.h>
#include <windows.h>
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (!n)
        return NULL;
    wchar_t *w = parse_alloc((size_t)n * sizeof *w);
    if (w && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n)) {
        parse_free(w);
        return NULL;
    }
    return w;
}
FILE *parse_fopen(const char *path, const char *mode) {
    if (!path || !mode)
        return NULL;
    wchar_t *p = wide(path), *m = wide(mode);
    FILE *f = p && m ? _wfopen(p, m) : NULL;
    parse_free(p);
    parse_free(m);
    return f;
}
double parse_monotonic_seconds(void) {
    LARGE_INTEGER t, f;
    if (!QueryPerformanceCounter(&t) || !QueryPerformanceFrequency(&f))
        return 0;
    return (double)t.QuadPart / (double)f.QuadPart;
}
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
FILE *parse_fopen(const char *path, const char *mode) {
    return path && mode ? fopen(path, mode) : NULL;
}
double parse_monotonic_seconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return 0;
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
#endif
ParseStatus parse_read_file(const char *path, ParseString *out) {
    if (!path || !out)
        return PARSE_INVALID;
    FILE *f = parse_fopen(path, "rb");
    if (!f)
        return errno == ENOENT ? PARSE_NOTFOUND : PARSE_IO;
    ParseString s = {0};
    char chunk[8192];
    ParseStatus r = PARSE_OK;
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f))) {
        r = parse_string_append(&s, chunk, n);
        if (r)
            break;
    }
    if (ferror(f))
        r = PARSE_IO;
    if (fclose(f) && !r)
        r = PARSE_IO;
    if (!r && !s.data)
        r = parse_string_append(&s, "", 0);
    if (r) {
        parse_string_destroy(&s);
        return r;
    }
    parse_string_destroy(out);
    *out = s;
    return PARSE_OK;
}
ParseStatus parse_write_file(const char *path, const char *data, size_t len) {
    if (!path || !*path || (!data && len))
        return PARSE_INVALID;
#ifdef _WIN32
    wchar_t *target = wide(path);
    if (!target)
        return PARSE_INVALID;
    DWORD attr = GetFileAttributesW(target);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        parse_free(target);
        return PARSE_UNSUPPORTED;
    }
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    DWORD size = GetFullPathNameW(target, MAX_PATH, dir, NULL);
    if (!size || size >= MAX_PATH) {
        parse_free(target);
        return PARSE_UNSUPPORTED;
    }
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (!slash) {
        parse_free(target);
        return PARSE_IO;
    }
    slash[1] = 0;
    if (!GetTempFileNameW(dir, L"prs", 0, tmp)) {
        parse_free(target);
        return PARSE_IO;
    }
    FILE *f = _wfopen(tmp, L"wb");
    bool ok = f != NULL;
    if (f) {
        if (len && fwrite(data, 1, len, f) != len)
            ok = false;
        if (fflush(f))
            ok = false;
        if (fclose(f))
            ok = false;
    }
    if (ok)
        ok = MoveFileExW(tmp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok)
        DeleteFileW(tmp);
    parse_free(target);
    return ok ? PARSE_OK : PARSE_IO;
#else
    struct stat st;
    int found = lstat(path, &st);
    if (found == 0 && !S_ISREG(st.st_mode))
        return PARSE_UNSUPPORTED;
    if (found && errno != ENOENT)
        return PARSE_IO;
    ParseString tmp = {0};
    ParseStatus r = parse_string_append(&tmp, path, strlen(path));
    if (!r)
        r = parse_string_append(&tmp, ".parse-XXXXXX", 13);
    if (r) {
        parse_string_destroy(&tmp);
        return r;
    }
    int fd = mkstemp(tmp.data);
    if (fd < 0) {
        parse_string_destroy(&tmp);
        return PARSE_IO;
    }
    if (found == 0 && fchmod(fd, st.st_mode & 0777))
        r = PARSE_IO;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        r = PARSE_IO;
    } else {
        if (!r && len && fwrite(data, 1, len, f) != len)
            r = PARSE_IO;
        if (fflush(f))
            r = PARSE_IO;
        if (!r && fsync(fd))
            r = PARSE_IO;
        if (fclose(f))
            r = PARSE_IO;
    }
    if (!r && rename(tmp.data, path))
        r = PARSE_IO;
    if (r)
        unlink(tmp.data);
    parse_string_destroy(&tmp);
    return r;
#endif
}
