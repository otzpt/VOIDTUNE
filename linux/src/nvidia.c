#include "nvidia.h"
#include "sys.h"

#include <dlfcn.h>
#include <stdbool.h>
#include <string.h>

/* The few NVML declarations used here, so building needs no NVIDIA package. The library keeps
 * these stable: https://docs.nvidia.com/deploy/nvml-api/ */
typedef void *Device;
typedef struct { unsigned long long total, free, used; } Memory;
typedef struct { unsigned gpu, memory; } Utilization;

static int (*init)(void);
static int (*get_count)(unsigned *);
static int (*get_handle)(unsigned, Device *);
static int (*get_name)(Device, char *, unsigned);
static int (*get_temperature)(Device, int, unsigned *);
static int (*get_power)(Device, unsigned *);
static int (*get_clock)(Device, int, unsigned *);
static int (*get_fan)(Device, unsigned *);
static int (*get_memory)(Device, Memory *);
static int (*get_utilization)(Device, Utilization *);

/* dlsym returns void *, which ISO C can't cast to a function pointer; copying the bits is the
 * form POSIX documents. */
static bool load(void *lib, const char *name, void *fn)
{
    void *sym = dlsym(lib, name);
    memcpy(fn, &sym, sizeof sym);
    return sym != NULL;
}

static bool start(void)
{
    static int state; /* 0 = not tried, 1 = ready, -1 = unavailable */
    if (state)
        return state > 0;
    state = -1;
    void *lib = dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (lib && load(lib, "nvmlInit_v2", &init) && load(lib, "nvmlDeviceGetCount_v2", &get_count)
        && load(lib, "nvmlDeviceGetHandleByIndex_v2", &get_handle) && load(lib, "nvmlDeviceGetName", &get_name)
        && load(lib, "nvmlDeviceGetTemperature", &get_temperature)
        && load(lib, "nvmlDeviceGetPowerUsage", &get_power) && load(lib, "nvmlDeviceGetClockInfo", &get_clock)
        && load(lib, "nvmlDeviceGetFanSpeed", &get_fan) && load(lib, "nvmlDeviceGetMemoryInfo", &get_memory)
        && load(lib, "nvmlDeviceGetUtilizationRates", &get_utilization) && init() == 0)
        state = 1;
    return state > 0;
}

/* Asking a sleeping laptop GPU for its temperature would wake it up. */
static bool any_awake(void)
{
    glob_t g;
    if (!sys_glob("/sys/bus/pci/drivers/nvidia/*:*/power/runtime_status", &g))
        return false;
    bool awake = false;
    for (size_t i = 0; i < g.gl_pathc; i++) {
        char s[32];
        if (sys_read(sys_strip(g.gl_pathv[i]), s, sizeof s) && strcmp(s, "suspended") != 0)
            awake = true;
    }
    globfree(&g);
    return awake;
}

/* SIMPLIFICATION: once loaded, NVML stays open, which can keep a laptop GPU from sleeping while
 * the window is open. Call nvmlShutdown after each read if that turns out to matter. */
void nvidia_read(Status *st, void (*add)(Status *, const char *, const char *, const char *, ...))
{
    unsigned n = 0, v;
    if (!any_awake() || !start() || get_count(&n) != 0)
        return;
    for (unsigned i = 0; i < n; i++) {
        Device d;
        Memory m;
        Utilization u;
        char name[40];
        if (get_handle(i, &d) != 0 || get_name(d, name, sizeof name) != 0)
            continue;
        if (get_utilization(d, &u) == 0)
            add(st, name, "Use", "%u %%", u.gpu);
        if (get_temperature(d, 0, &v) == 0)
            add(st, name, "Temperature", "%u °C", v);
        if (get_clock(d, 0, &v) == 0)
            add(st, name, "Clock", "%u MHz", v);
        if (get_power(d, &v) == 0)
            add(st, name, "Power", "%.1f W", v / 1000.0);
        if (get_fan(d, &v) == 0)
            add(st, name, "Fan", "%u %%", v);
        if (get_memory(d, &m) == 0)
            add(st, name, "Memory", "%.1f of %.1f GiB", (double)m.used / 1073741824,
                (double)m.total / 1073741824);
    }
}
