#include "sys.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PATH_SIZE 512

const char *sys_root(void)
{
    const char *root = getenv("VOIDTUNE_ROOT");
    return root ? root : "";
}

static bool full_path(const char *path, char *out)
{
    int n = snprintf(out, PATH_SIZE, "%s%s", sys_root(), path);
    if (n < 0 || n >= PATH_SIZE) {
        errno = ENAMETOOLONG;
        return false;
    }
    return true;
}

bool sys_read(const char *path, char *buf, size_t size)
{
    char full[PATH_SIZE];
    if (!full_path(path, full))
        return false;
    FILE *f = fopen(full, "re");
    if (!f)
        return false;
    bool ok = fgets(buf, (int)size, f) != NULL;
    fclose(f);
    if (ok)
        buf[strcspn(buf, "\n")] = '\0';
    return ok;
}

bool sys_read_long(const char *path, long long *out)
{
    char buf[64], *end;
    if (!sys_read(path, buf, sizeof buf))
        return false;
    errno = 0;
    long long v = strtoll(buf, &end, 10);
    if (end == buf || errno)
        return false;
    *out = v;
    return true;
}

bool sys_write(const char *path, const char *value)
{
    char full[PATH_SIZE];
    if (!full_path(path, full))
        return false;
    /* A single write(): the kernel reports a rejected value from that call. */
    int fd = open(full, O_WRONLY | O_TRUNC | O_CLOEXEC);
    if (fd < 0)
        return false;
    size_t len = strlen(value);
    ssize_t n = write(fd, value, len);
    int saved = n < 0 ? errno : EIO;
    close(fd);
    errno = saved;
    return n == (ssize_t)len;
}

bool sys_glob(const char *pattern, glob_t *out)
{
    char full[PATH_SIZE];
    return full_path(pattern, full) && glob(full, 0, NULL, out) == 0;
}

const char *sys_strip(const char *path)
{
    return path + strlen(sys_root());
}

void sys_sibling(const char *path, const char *name, char *out, size_t size)
{
    const char *slash = strrchr(path, '/');
    int dir = slash ? (int)(slash - path) : 0;
    snprintf(out, size, "%.*s/%s", dir, path, name);
}
