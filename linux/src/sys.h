/* sys.h - reading and writing kernel interface files */
#ifndef SYS_H
#define SYS_H

#include <glob.h>
#include <stdbool.h>
#include <stddef.h>

/* Every path below goes through the VOIDTUNE_ROOT prefix, which the tests point at a fake tree. */
const char *sys_root(void);

/* Reads the first line of a file without its newline. */
bool sys_read(const char *path, char *buf, size_t size);
bool sys_read_long(const char *path, long long *out);

/* Writes value to an existing file. On failure errno says why. */
bool sys_write(const char *path, const char *value);

/* Matching paths in sorted order, without the prefix. Free with globfree() on true. */
bool sys_glob(const char *pattern, glob_t *out);

/* Strips the prefix from a path returned by sys_glob(). */
const char *sys_strip(const char *path);

/* Replaces the last component: ("/a/b", "c") gives "/a/c". */
void sys_sibling(const char *path, const char *name, char *out, size_t size);

#endif
