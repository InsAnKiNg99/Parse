#define _GNU_SOURCE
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

#ifdef _WIN32
static ParseStatus win_status(DWORD error) {
    return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? PARSE_CONFLICT : PARSE_IO;
}
#endif
ParseStatus parse_path_kind(const char *path, bool *directory) {
    if (!path || !*path || !directory)
        return PARSE_INVALID;
#ifdef _WIN32
    wchar_t *w = wide(path);
    if (!w)
        return PARSE_NOMEM;
    DWORD attr = GetFileAttributesW(w);
    parse_free(w);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return PARSE_IO;
    if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
        return PARSE_UNSUPPORTED;
    *directory = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat info;
    if (lstat(path, &info))
        return PARSE_IO;
    if (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))
        return PARSE_UNSUPPORTED;
    *directory = S_ISDIR(info.st_mode);
#endif
    return PARSE_OK;
}
ParseStatus parse_make_dir_exclusive(const char *path) {
    if (!path || !*path)
        return PARSE_INVALID;
#ifdef _WIN32
    wchar_t *w = wide(path);
    if (!w)
        return PARSE_NOMEM;
    ParseStatus r = CreateDirectoryW(w, NULL) ? PARSE_OK : win_status(GetLastError());
    parse_free(w);
    return r;
#else
    if (mkdir(path, 0700) == 0)
        return PARSE_OK;
    return errno == EEXIST ? PARSE_CONFLICT : PARSE_IO;
#endif
}
ParseStatus parse_move_exclusive(const char *source, const char *destination) {
    if (!source || !*source || !destination || !*destination)
        return PARSE_INVALID;
#ifdef _WIN32
    wchar_t *src = wide(source), *dst = wide(destination);
    ParseStatus r = !src || !dst               ? PARSE_NOMEM
                    : MoveFileExW(src, dst, 0) ? PARSE_OK
                                               : win_status(GetLastError());
    parse_free(src);
    parse_free(dst);
    return r;
#elif defined(__linux__) && defined(RENAME_NOREPLACE)
    if (renameat2(AT_FDCWD, source, AT_FDCWD, destination, RENAME_NOREPLACE) == 0)
        return PARSE_OK;
    if (errno == EEXIST)
        return PARSE_CONFLICT;
    return errno == EXDEV || errno == ENOSYS || errno == EINVAL ? PARSE_UNSUPPORTED : PARSE_IO;
#else
    return PARSE_UNSUPPORTED;
#endif
}
/* NULL source creates an empty file. Open the destination exactly once. */
ParseStatus parse_copy_exclusive(const char *source, const char *destination) {
    if (!destination || !*destination)
        return PARSE_INVALID;
    if (source) {
        bool directory = false;
        ParseStatus r = parse_path_kind(source, &directory);
        if (r || directory)
            return r ? r : PARSE_UNSUPPORTED;
    }
#ifdef _WIN32
    wchar_t *src = source ? wide(source) : NULL, *dst = wide(destination);
    ParseStatus r = PARSE_NOMEM;
    if (dst && (!source || src)) {
        if (source)
            r = CopyFileW(src, dst, TRUE) ? PARSE_OK : win_status(GetLastError());
        else {
            HANDLE f =
                CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f == INVALID_HANDLE_VALUE)
                r = win_status(GetLastError());
            else
                r = CloseHandle(f) ? PARSE_OK : PARSE_IO;
        }
    }
    parse_free(src);
    parse_free(dst);
    return r;
#else
    int in = source ? open(source, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    struct stat st;
    if (source && in < 0)
        return PARSE_IO;
    if (source && (fstat(in, &st) || !S_ISREG(st.st_mode))) {
        close(in);
        return PARSE_UNSUPPORTED;
    }
    int out = open(destination, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (out < 0) {
        ParseStatus r = errno == EEXIST ? PARSE_CONFLICT : PARSE_IO;
        if (in >= 0)
            close(in);
        return r;
    }
    ParseStatus r = PARSE_OK;
    char bytes[32768];
    while (!r && in >= 0) {
        ssize_t n = read(in, bytes, sizeof bytes);
        if (!n)
            break;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            r = PARSE_IO;
            break;
        }
        for (ssize_t offset = 0; offset < n;) {
            ssize_t wrote = write(out, bytes + offset, (size_t)(n - offset));
            if (wrote < 0 && errno == EINTR)
                continue;
            if (wrote <= 0) {
                r = PARSE_IO;
                break;
            }
            offset += wrote;
        }
    }
    if (in >= 0)
        close(in);
    if (close(out))
        r = PARSE_IO;
    return r;
#endif
}
