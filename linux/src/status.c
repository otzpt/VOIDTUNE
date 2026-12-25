#include "status.h"
#include "nvidia.h"
#include "sys.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PATH_SIZE 512

__attribute__((format(printf, 4, 5)))
static void add(Status *st, const char *group, const char *label, const char *fmt, ...)
{
    if (st->count == MAX_READINGS)
        return;
    Reading *r = &st->readings[st->count++];
    snprintf(r->group, sizeof r->group, "%s", group);
    snprintf(r->label, sizeof r->label, "%s", label);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->value, sizeof r->value, fmt, ap);
    va_end(ap);

    /* Read back from the text, which printf and sscanf format the same way in every language. */
    double part, whole;
    char percent;
    r->level = -1;
    if (sscanf(r->value, "%lf of %lf", &part, &whole) == 2 && whole > 0)
        r->level = part / whole;
    else if (sscanf(r->value, "%lf %c", &part, &percent) == 2 && percent == '%')
        r->level = part / 100;
}

__attribute__((format(printf, 3, 4)))
static void note(Status *st, bool urgent, const char *fmt, ...)
{
    if (st->note_count == MAX_NOTES)
        return;
    va_list ap;
    va_start(ap, fmt);
    Note *n = &st->notes[st->note_count++];
    vsnprintf(n->text, sizeof n->text, fmt, ap);
    n->urgent = urgent;
    va_end(ap);
}

/* Value of the first "key<sep>value" line in a file such as os-release or cpuinfo. */
static bool find_key(const char *path, const char *key, char sep, char *out, size_t size)
{
    char full[PATH_SIZE], line[1024];
    snprintf(full, sizeof full, "%s%s", sys_root(), path);
    FILE *f = fopen(full, "re");
    if (!f)
        return false;
    bool found = false;
    size_t len = strlen(key);
    while (!found && fgets(line, sizeof line, f)) {
        char *v = strchr(line, sep);
        if (strncmp(line, key, len) != 0 || !v || line + len + strspn(line + len, " \t") != v)
            continue;
        v++;
        v += strspn(v, " \t\"");
        v[strcspn(v, "\"\n")] = '\0';
        snprintf(out, size, "%s", v);
        found = true;
    }
    fclose(f);
    return found;
}

static long long meminfo_kb(const char *key)
{
    char v[64];
    return find_key("/proc/meminfo", key, ':', v, sizeof v) ? atoll(v) : 0;
}

static bool cpu_times(unsigned long long *busy, unsigned long long *total)
{
    char line[256];
    unsigned long long t[8] = { 0 };
    if (!sys_read("/proc/stat", line, sizeof line)
        || sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5],
                  &t[6], &t[7]) != 8)
        return false;
    *total = 0;
    for (int i = 0; i < 8; i++)
        *total += t[i];
    *busy = *total - t[3] - t[4]; /* idle and iowait */
    return true;
}

static void read_cpu(Status *st)
{
    static unsigned long long last_busy, last_total;
    unsigned long long busy, total;
    char model[96];
    if (find_key("/proc/cpuinfo", "model name", ':', model, sizeof model))
        add(st, "CPU", "Model", "%s", model);

    if (!last_total && cpu_times(&last_busy, &last_total))
        nanosleep(&(struct timespec){ .tv_nsec = 200000000 }, NULL);
    if (cpu_times(&busy, &total)) {
        if (total > last_total && busy >= last_busy)
            add(st, "CPU", "Use", "%.0f %%", 100.0 * (double)(busy - last_busy) / (double)(total - last_total));
        last_busy = busy;
        last_total = total;
    }

    glob_t g;
    if (!sys_glob("/sys/devices/system/cpu/cpufreq/policy*/scaling_cur_freq", &g))
        return;
    long long sum = 0, max = 0, khz;
    int n = 0;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        if (!sys_read_long(sys_strip(g.gl_pathv[i]), &khz))
            continue;
        sum += khz;
        n++;
        if (khz > max)
            max = khz;
    }
    globfree(&g);
    if (n) {
        add(st, "CPU", "Average clock", "%.2f GHz", (double)sum / n / 1e6);
        add(st, "CPU", "Fastest core", "%.2f GHz", (double)max / 1e6);
    }
}

static void read_memory(Status *st)
{
    double gib = 1048576.0;
    long long total = meminfo_kb("MemTotal"), avail = meminfo_kb("MemAvailable");
    long long swap = meminfo_kb("SwapTotal"), swap_free = meminfo_kb("SwapFree");
    if (total)
        add(st, "Memory", "Used", "%.1f of %.1f GiB", (double)(total - avail) / gib, (double)total / gib);
    if (swap)
        add(st, "Memory", "Swap used", "%.1f of %.1f GiB", (double)(swap - swap_free) / gib, (double)swap / gib);

    char line[128];
    int avg60; /* whole percent: %f would expect a decimal comma in some languages */
    if (sys_read("/proc/pressure/memory", line, sizeof line) && sscanf(line, "some avg10=%*d.%*d avg60=%d", &avg60) == 1
        && avg60 >= 10)
        note(st, true, "Programs spent %d %% of the last minute waiting for memory. Close something large.", avg60);
}

typedef struct {
    const char *prefix; /* of the driver name, since some end in a device address */
    const char *group;
    const char *row; /* set for devices shown as one line each inside a shared group */
} Chip;

static const Chip *find_chip(const char *name)
{
    static const Chip known[] = {
        { "k10temp", "CPU", NULL },         { "zenpower", "CPU", NULL },     { "coretemp", "CPU", NULL },
        { "amdgpu", "AMD GPU", NULL },      { "acpitz", "Mainboard", NULL }, { "nvme", "Drives", "SSD" },
        { "drivetemp", "Drives", "Drive" }, { "spd5118", "Memory", "Module" }, { "jc42", "Memory", "Module" },
        { "r8169", "Network", "Ethernet" }, { "ath", "Network", "Wi-Fi" },   { "iwlwifi", "Network", "Wi-Fi" },
        { "mt7", "Network", "Wi-Fi" },      { "prom21_xhci", "Chipset", "Chip" },
    };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
        if (strncmp(name, known[i].prefix, strlen(known[i].prefix)) == 0)
            return &known[i];
    return NULL;
}

/* Plain names for the drivers' sensor labels. */
static const char *plain_label(const char *label)
{
    static const char *const names[][2] = {
        { "Tctl", "Temperature" }, { "Package id 0", "Temperature" }, { "edge", "Temperature" },
        { "junction", "Hotspot" }, { "mem", "Memory" },               { "Tccd1", "Core chip 1" },
        { "Tccd2", "Core chip 2" }, { "PPT", "Power" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(label, names[i][0]) == 0)
            return names[i][1];
    return label;
}

/* Adds every <kind>N_<suffix> reading of one hwmon chip. With row set, only the first sensor is
 * shown, under that name: on drives it is the one the manufacturer's limits refer to. */
static int read_sensors(Status *st, const char *dir, const char *group, const char *row, const char *kind,
                        const char *suffix)
{
    char pattern[PATH_SIZE];
    snprintf(pattern, sizeof pattern, "%s/%s[%s]*_%s", dir, kind, row ? "1" : "0-9", suffix);
    glob_t g;
    int added = 0;
    if (!sys_glob(pattern, &g))
        return 0;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        const char *path = sys_strip(g.gl_pathv[i]);
        const char *file = strrchr(path, '/') + 1;
        int stem = (int)strcspn(file, "_");
        char other[PATH_SIZE], name[64], label[48];
        long long v, crit;
        if (!sys_read_long(path, &v))
            continue; /* the sensor exists but has nothing to report, such as a sleeping GPU */
        snprintf(name, sizeof name, "%.*s_label", stem, file);
        sys_sibling(path, name, other, sizeof other);
        const char *shown = row ? row : sys_read(other, label, sizeof label) ? plain_label(label) : NULL;

        if (strcmp(kind, "temp") == 0) {
            if (v <= -40000 || v > 150000)
                continue; /* unconnected sensors report values like -128 or 255 */
            add(st, group, shown ? shown : "Temperature", "%.0f °C", (double)v / 1000);
            snprintf(name, sizeof name, "%.*s_crit", stem, file);
            sys_sibling(path, name, other, sizeof other);
            if (sys_read_long(other, &crit) && crit > 0 && v >= crit - 5000)
                note(st, true, "%s is at %.0f °C, close to its %.0f °C limit. Check its cooling.", row ? row : group,
                     (double)v / 1000, (double)crit / 1000);
        } else if (strcmp(kind, "fan") == 0) {
            snprintf(name, sizeof name, "Fan %.*s", stem - 3, file + 3);
            add(st, group, shown ? shown : name, "%lld RPM", v);
        } else {
            add(st, group, shown ? shown : "Power", "%.1f W", (double)v / 1e6);
        }
        added++;
    }
    globfree(&g);
    return added;
}

static bool same_kind(const char *a, const char *b)
{
    const Chip *x = find_chip(a), *y = find_chip(b);
    if (!x || !y)
        return strcmp(a, b) == 0;
    return strcmp(x->group, y->group) == 0 && (!x->row || strcmp(x->row, y->row) == 0);
}

static void read_hwmon(Status *st)
{
    glob_t g;
    int fans = 0;
    if (!sys_glob("/sys/class/hwmon/hwmon*/name", &g))
        return;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        char name[32], other[PATH_SIZE], dir[PATH_SIZE], group[48], row[48], model[48];
        const char *path = sys_strip(g.gl_pathv[i]);
        if (!sys_read(path, name, sizeof name))
            continue;
        int nth = 1, total = 0;
        for (size_t j = 0; j < g.gl_pathc; j++) {
            if (sys_read(sys_strip(g.gl_pathv[j]), other, sizeof other) && same_kind(name, other)) {
                total++;
                nth += j < i;
            }
        }
        const Chip *chip = find_chip(name);
        const char *base = chip ? chip->group : name;
        snprintf(dir, sizeof dir, "%.*s", (int)(strrchr(path, '/') - path), path);

        if (chip && chip->row) {
            snprintf(row, sizeof row, total > 1 ? "%s %d" : "%s", chip->row, nth);
            snprintf(other, sizeof other, "%.400s/device/model", dir);
            if (strcmp(base, "Drives") == 0 && sys_read(other, model, sizeof model)) {
                for (size_t n = strlen(model); n && model[n - 1] == ' ';)
                    model[--n] = '\0'; /* the kernel pads it with spaces */
                if (*model)
                    snprintf(row, sizeof row, "%s", model);
            }
            read_sensors(st, dir, base, row, "temp", "input");
            continue;
        }
        snprintf(group, sizeof group, total > 1 && nth > 1 ? "%s %d" : "%s", base, nth);
        read_sensors(st, dir, group, NULL, "temp", "input");
        int found = read_sensors(st, dir, group, NULL, "fan", "input");
        bool amdgpu = strcmp(name, "amdgpu") == 0;
        if (!amdgpu)
            fans += found;

        /* A GPU built into the CPU reports the power of the whole chip, and the driver gives it no
         * power cap: https://docs.kernel.org/gpu/amdgpu/thermal.html */
        snprintf(other, sizeof other, "%.400s/power1_cap", dir);
        long long cap;
        bool built_in = amdgpu && !sys_read_long(other, &cap);
        if (!read_sensors(st, dir, built_in ? "CPU" : group, built_in ? "Package power" : NULL, "power", "input"))
            read_sensors(st, dir, built_in ? "CPU" : group, built_in ? "Package power" : NULL, "power", "average");
    }
    globfree(&g);
    if (!fans)
        note(st, false, "No case or CPU fan sensors found. Desktops often need a mainboard sensor driver for them, "
                 "which sensors-detect from lm_sensors can find.");
}

static void read_battery(Status *st)
{
    glob_t g;
    if (!sys_glob("/sys/class/power_supply/BAT*/capacity", &g))
        return;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        const char *path = sys_strip(g.gl_pathv[i]);
        char other[PATH_SIZE], state[32] = "unknown";
        long long pct;
        sys_sibling(path, "status", other, sizeof other);
        sys_read(other, state, sizeof state);
        if (sys_read_long(path, &pct))
            add(st, "Battery", "Charge", "%lld %%, %s", pct, state);
    }
    globfree(&g);
}

void status_note_services(Status *st)
{
    /* /proc/PID/comm is cut to 15 characters. */
    static const char *const comms[][2] = {
        { "power-profiles-", "power-profiles-daemon" }, { "tuned", "tuned" }, { "auto-cpufreq", "auto-cpufreq" },
    };
    glob_t g;
    if (!sys_glob("/proc/[0-9]*/comm", &g))
        return;
    for (size_t k = 0; k < sizeof comms / sizeof comms[0]; k++) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            char comm[32];
            if (!sys_read(sys_strip(g.gl_pathv[i]), comm, sizeof comm) || strcmp(comm, comms[k][0]) != 0)
                continue;
            note(st, false, "%s is running and can overwrite CPU settings made here.", comms[k][1]);
            break;
        }
    }
    globfree(&g);
}

/* The parts people look at first come first, the rest by name. */
static int rank(const char *group)
{
    if (strncmp(group, "CPU", 3) == 0)
        return 0;
    if (strncmp(group, "NVIDIA", 6) == 0 || strncmp(group, "AMD GPU", 7) == 0)
        return 1;
    return strcmp(group, "Memory") == 0 ? 2 : 3;
}

static int by_group(const void *a, const void *b)
{
    const Reading *x = *(const Reading *const *)a, *y = *(const Reading *const *)b;
    int c = rank(x->group) - rank(y->group);
    if (!c)
        c = strcmp(x->group, y->group);
    return c ? c : (x > y) - (x < y); /* keep the reading order inside a group */
}

/* The CPU appears in both cpufreq and hwmon, so bring each group's readings together. */
static void sort_readings(Status *st)
{
    const Reading *order[MAX_READINGS];
    static Reading sorted[MAX_READINGS];
    for (int i = 0; i < st->count; i++)
        order[i] = &st->readings[i];
    qsort(order, (size_t)st->count, sizeof order[0], by_group);
    for (int i = 0; i < st->count; i++)
        sorted[i] = *order[i];
    memcpy(st->readings, sorted, (size_t)st->count * sizeof sorted[0]);
}

void status_read(Status *st)
{
    st->count = st->note_count = 0;
    char v[96];
    if (find_key("/etc/os-release", "PRETTY_NAME", '=', v, sizeof v))
        add(st, "System", "Distribution", "%s", v);
    if (sys_read("/proc/sys/kernel/osrelease", v, sizeof v))
        add(st, "System", "Kernel", "%s", v);
    read_cpu(st);
    read_memory(st);
    read_hwmon(st);
    nvidia_read(st, add);
    read_battery(st);
    sort_readings(st);
}
