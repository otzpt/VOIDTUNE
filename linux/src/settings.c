#include "settings.h"
#include "sys.h"

#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

/* /run is emptied at boot, which is also when the kernel forgets these settings. */
#define STATE_DIR "/run/voidtune"
#define ORIGINAL STATE_DIR "/original"
#define LINE_SIZE 512

typedef struct {
    const char *label;
    const char *raw;
} Choice;

struct Setting {
    SettingInfo info;
    const char *files;        /* glob: one file per CPU policy, or a single file */
    const char *choices_file; /* sibling file listing the values, or NULL to use fixed */
    Choice fixed[2];
};

/* Undo restores in this order. The governor has to come before the energy preference, which
 * the kernel refuses to change under the performance governor. */
static const Setting table[] = {
    { { "profile", "Power profile", "Power and fan behaviour set by the computer's manufacturer.", "CPU" },
      "/sys/firmware/acpi/platform_profile", "platform_profile_choices", { { 0 } } },
    { { "governor", "CPU governor", "Performance keeps the clock high even when the computer is idle.", "CPU" },
      "/sys/devices/system/cpu/cpufreq/policy*/scaling_governor", "scaling_available_governors", { { 0 } } },
    { { "energy", "CPU energy preference", "Tells the CPU whether to favour speed or saving power.", "CPU" },
      "/sys/devices/system/cpu/cpufreq/policy*/energy_performance_preference",
      "energy_performance_available_preferences", { { 0 } } },
    { { "boost", "CPU boost", "Off keeps the CPU at base clock: slower, cooler, less power.", "CPU" },
      "/sys/devices/system/cpu/cpufreq/boost", NULL, { { "on", "1" }, { "off", "0" } } },
    { { "boost", "CPU boost", "Off keeps the CPU at base clock: slower, cooler, less power.", "CPU" },
      "/sys/devices/system/cpu/intel_pstate/no_turbo", NULL, { { "on", "0" }, { "off", "1" } } },
    { { "splitlock", "Split lock slowdown",
        "Off lets the few games and programs that use split locks run at full speed, but they can then "
        "slow down everything else.", "Games and programs" },
      "/proc/sys/kernel/split_lock_mitigate", NULL, { { "on", "1" }, { "off", "0" } } },
    { { "hugepages", "Huge pages",
        "Always can speed up programs that use a lot of memory, but uses more of it. Affects programs "
        "started afterwards.", "Games and programs" },
      "/sys/kernel/mm/transparent_hugepage/enabled", "enabled", { { 0 } } },
    { { "pcie", "PCIe power saving",
        "Performance keeps the links to the GPU and SSDs awake: less delay, more power.", "Devices" },
      "/sys/module/pcie_aspm/parameters/policy", "policy", { { 0 } } },
};
enum { TABLE_SIZE = sizeof table / sizeof table[0] };

/* Reads a value. Some files list every choice and mark the current one: "always [madvise] never". */
static bool read_value(const char *path, char out[VALUE_SIZE])
{
    char line[LINE_SIZE];
    if (!sys_read(path, line, sizeof line))
        return false;
    char *start = strchr(line, '['), *end = start ? strchr(start, ']') : NULL;
    if (end) {
        *end = '\0';
        start++;
    } else {
        start = line;
    }
    if (strlen(start) >= VALUE_SIZE)
        return false;
    strcpy(out, start);
    return true;
}

static bool available(const Setting *s)
{
    char value[VALUE_SIZE];
    return setting_current(s, value);
}

const Setting *setting_at(int index)
{
    for (int i = 0; i < TABLE_SIZE; i++)
        if (available(&table[i]) && index-- == 0)
            return &table[i];
    return NULL;
}

const Setting *setting_find(const char *id)
{
    for (int i = 0; i < TABLE_SIZE; i++)
        if (strcmp(table[i].info.id, id) == 0 && available(&table[i]))
            return &table[i];
    return NULL;
}

SettingInfo setting_info(const Setting *s)
{
    return s->info;
}

int setting_choices(const Setting *s, char out[MAX_CHOICES][VALUE_SIZE])
{
    int n = 0;
    if (!s->choices_file) {
        for (; n < 2; n++)
            snprintf(out[n], VALUE_SIZE, "%s", s->fixed[n].label);
        return n;
    }
    glob_t g;
    if (!sys_glob(s->files, &g))
        return 0;
    char path[LINE_SIZE], line[LINE_SIZE];
    sys_sibling(sys_strip(g.gl_pathv[0]), s->choices_file, path, sizeof path);
    globfree(&g);
    if (!sys_read(path, line, sizeof line))
        return 0;
    char *save = NULL;
    for (char *w = strtok_r(line, " []", &save); w && n < MAX_CHOICES; w = strtok_r(NULL, " []", &save))
        snprintf(out[n++], VALUE_SIZE, "%s", w);
    return n;
}

bool setting_current(const Setting *s, char out[VALUE_SIZE])
{
    glob_t g;
    if (!sys_glob(s->files, &g))
        return false;
    char value[VALUE_SIZE];
    bool ok = false;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        ok = read_value(sys_strip(g.gl_pathv[i]), value);
        if (!ok)
            break;
        if (i == 0) {
            snprintf(out, VALUE_SIZE, "%s", value);
        } else if (strcmp(out, value) != 0) {
            snprintf(out, VALUE_SIZE, "mixed");
            break;
        }
    }
    globfree(&g);
    for (int i = 0; ok && !s->choices_file && i < 2; i++) {
        if (strcmp(out, s->fixed[i].raw) == 0) {
            snprintf(out, VALUE_SIZE, "%s", s->fixed[i].label);
            break;
        }
    }
    return ok;
}

/* Turns a user-facing value into what the kernel expects, or NULL when it isn't allowed. */
static const char *to_raw(const Setting *s, const char *value)
{
    if (!s->choices_file) {
        for (int i = 0; i < 2; i++)
            if (strcmp(value, s->fixed[i].label) == 0)
                return s->fixed[i].raw;
        return NULL;
    }
    char choices[MAX_CHOICES][VALUE_SIZE];
    int n = setting_choices(s, choices);
    for (int i = 0; i < n; i++)
        if (strcmp(value, choices[i]) == 0)
            return value;
    return NULL;
}

static bool fail(char *err, size_t size, const char *what, const char *path)
{
    int e = errno;
    snprintf(err, size, "%s %s: %s", what, path, strerror(e));
    return false;
}

/* Serialises changes from two VOIDTUNE processes. Closing the descriptor releases it. */
static int lock_state(char *err, size_t size)
{
    char dir[LINE_SIZE];
    snprintf(dir, sizeof dir, "%s%s", sys_root(), STATE_DIR);
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        fail(err, size, "cannot create", dir);
        return -1;
    }
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0 || flock(fd, LOCK_EX) != 0) {
        fail(err, size, "cannot lock", dir);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    return fd;
}

bool settings_changed(void)
{
    char path[LINE_SIZE];
    snprintf(path, sizeof path, "%s%s", sys_root(), ORIGINAL);
    return access(path, F_OK) == 0;
}

/* Records "path=value" for every setting. Written to a temporary name first, so an interrupted
 * save never leaves a partial file that undo would trust. */
static bool save_original(char *err, size_t size)
{
    if (settings_changed())
        return true;
    char path[LINE_SIZE], tmp[LINE_SIZE];
    snprintf(path, sizeof path, "%s%s", sys_root(), ORIGINAL);
    snprintf(tmp, sizeof tmp, "%s%s.tmp", sys_root(), ORIGINAL);
    FILE *f = fopen(tmp, "we");
    if (!f)
        return fail(err, size, "cannot write", tmp);
    for (int i = 0; i < TABLE_SIZE; i++) {
        glob_t g;
        if (!sys_glob(table[i].files, &g))
            continue;
        for (size_t j = 0; j < g.gl_pathc; j++) {
            char value[VALUE_SIZE];
            if (read_value(sys_strip(g.gl_pathv[j]), value))
                fprintf(f, "%s=%s\n", sys_strip(g.gl_pathv[j]), value);
        }
        globfree(&g);
    }
    bool bad = ferror(f) != 0;
    if (fclose(f) != 0 || bad || rename(tmp, path) != 0) {
        fail(err, size, "cannot save", path);
        unlink(tmp);
        return false;
    }
    return true;
}

static bool write_all(const Setting *s, const char *raw, char *err, size_t size)
{
    glob_t g;
    if (!sys_glob(s->files, &g)) {
        snprintf(err, size, "%s is no longer available", s->info.name);
        return false;
    }
    char(*old)[VALUE_SIZE] = calloc(g.gl_pathc, sizeof *old);
    if (!old) {
        globfree(&g);
        snprintf(err, size, "out of memory");
        return false;
    }
    bool ok = true;
    size_t done = 0;
    for (; ok && done < g.gl_pathc; done++) {
        const char *path = sys_strip(g.gl_pathv[done]);
        char now[VALUE_SIZE];
        if (!read_value(path, old[done])) {
            ok = fail(err, size, "cannot read", path);
        } else if (!sys_write(path, raw)) {
            ok = fail(err, size, "cannot write", path);
            old[done][0] = '\0'; /* unchanged, so nothing to roll back */
        } else if (!read_value(path, now) || strcmp(now, raw) != 0) {
            snprintf(err, size, "%s did not accept %s", path, raw);
            ok = false;
        }
    }
    for (size_t i = 0; !ok && i < done; i++)
        if (old[i][0] && !sys_write(sys_strip(g.gl_pathv[i]), old[i]))
            snprintf(err, size, "%s failed and could not be rolled back, run: voidtune undo", s->info.name);
    free(old);
    globfree(&g);
    return ok;
}

bool setting_change(const Setting *s, const char *value, char *err, size_t err_size)
{
    int lock = lock_state(err, err_size);
    if (lock < 0)
        return false;
    bool ok = false;
    const char *raw = to_raw(s, value);
    if (!raw)
        snprintf(err, err_size, "%s cannot be set to \"%s\" right now", s->info.name, value);
    else
        ok = save_original(err, err_size) && write_all(s, raw, err, err_size);
    close(lock);
    return ok;
}

/* Undo runs as root, so it only writes to files this program could have changed. */
static bool is_setting_file(const char *path)
{
    for (int i = 0; i < TABLE_SIZE; i++)
        if (fnmatch(table[i].files, path, FNM_PATHNAME) == 0)
            return true;
    return false;
}

bool settings_undo(char *err, size_t err_size)
{
    int lock = lock_state(err, err_size);
    if (lock < 0)
        return false;
    char path[LINE_SIZE], line[LINE_SIZE];
    snprintf(path, sizeof path, "%s%s", sys_root(), ORIGINAL);
    FILE *f = fopen(path, "re");
    if (!f) {
        bool nothing = errno == ENOENT;
        if (!nothing)
            fail(err, err_size, "cannot read", path);
        close(lock);
        return nothing;
    }
    /* Keep going after a failure: the rest should still be restored. */
    bool ok = true;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        char *value = strchr(line, '=');
        if (!value)
            continue;
        *value++ = '\0';
        if (!is_setting_file(line)) {
            snprintf(err, err_size, "%s names a file that is not a setting: %.200s", path, line);
            ok = false;
            continue;
        }
        char now[VALUE_SIZE];
        if (read_value(line, now) && strcmp(now, value) == 0)
            continue;
        if (!sys_write(line, value))
            ok = fail(err, err_size, "cannot restore", line);
    }
    fclose(f);
    if (ok && unlink(path) != 0)
        ok = fail(err, err_size, "cannot remove", path);
    close(lock);
    return ok;
}
