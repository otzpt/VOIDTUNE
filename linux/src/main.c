/* main.c - the voidtune command */
#include "settings.h"
#include "status.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef VERSION
#define VERSION "dev"
#endif

static const char usage[] =
    "Usage: voidtune [command]\n"
    "\n"
    "  status               temperatures, fans, clocks, power and memory (default)\n"
    "  settings             settings this machine supports, with their allowed values\n"
    "  set NAME=VALUE ...   change settings until the next reboot (needs root)\n"
    "  undo                 put back every setting changed since boot (needs root)\n"
    "  --version, --help\n"
    "\n"
    "Example: sudo voidtune set governor=powersave boost=off\n";

static int show_status(void)
{
    static Status st;
    status_read(&st);
    status_note_services(&st);
    for (int i = 0; i < st.count; i++) {
        const Reading *r = &st.readings[i];
        if (i == 0 || strcmp(r->group, st.readings[i - 1].group) != 0)
            printf("%s%s\n", i ? "\n" : "", r->group);
        printf("  %-14s %s\n", r->label, r->value);
    }
    if (st.note_count)
        printf("\nNotes\n");
    for (int i = 0; i < st.note_count; i++)
        printf("  %s\n", st.notes[i].text);
    return 0;
}

static int show_settings(void)
{
    const Setting *s;
    for (int i = 0; (s = setting_at(i)); i++) {
        char value[VALUE_SIZE] = "unknown", choices[MAX_CHOICES][VALUE_SIZE];
        SettingInfo info = setting_info(s);
        setting_current(s, value);
        printf("%-10s %s\n%-10s %s\n%-10s allowed:", info.id, value, "", info.help, "");
        int n = setting_choices(s, choices);
        for (int j = 0; j < n; j++)
            printf(" %s", choices[j]);
        printf("\n\n");
    }
    puts(settings_changed() ? "Changed since boot. Put everything back with: sudo voidtune undo"
                            : "Nothing changed since boot.");
    return 0;
}

static int need_root(void)
{
    /* The test tree is owned by the user running the tests. */
    if (geteuid() == 0 || getenv("VOIDTUNE_ROOT"))
        return 0;
    fputs("voidtune: this needs root, run it with sudo\n", stderr);
    return 1;
}

static int set(int count, char **pairs)
{
    if (count == 0) {
        fputs("voidtune: set needs NAME=VALUE, see: voidtune settings\n", stderr);
        return 2;
    }
    for (int i = 0; i < count; i++) {
        char id[32], err[640];
        const char *eq = strchr(pairs[i], '=');
        if (!eq || (size_t)(eq - pairs[i]) >= sizeof id) {
            fprintf(stderr, "voidtune: expected NAME=VALUE, got: %s\n", pairs[i]);
            return 2;
        }
        snprintf(id, sizeof id, "%.*s", (int)(eq - pairs[i]), pairs[i]);
        const Setting *s = setting_find(id);
        if (!s) {
            fprintf(stderr, "voidtune: this machine has no setting called %s\n", id);
            return 1;
        }
        if (!setting_change(s, eq + 1, err, sizeof err)) {
            fprintf(stderr, "voidtune: %s\n", err);
            return 1;
        }
        printf("%s is now %s\n", setting_info(s).name, eq + 1);
    }
    return 0;
}

static int undo(void)
{
    char err[640];
    bool changed = settings_changed();
    if (!settings_undo(err, sizeof err)) {
        fprintf(stderr, "voidtune: %s\n", err);
        return 1;
    }
    puts(changed ? "Every setting is back to its original value" : "Nothing to undo");
    return 0;
}

int main(int argc, char **argv)
{
    /* pkexec keeps the caller's umask. With 0, the saved values that undo writes back as root
     * would be created writable by everyone. */
    umask(022);
    const char *cmd = argc > 1 ? argv[1] : "status";
    if (strcmp(cmd, "status") == 0)
        return show_status();
    if (strcmp(cmd, "settings") == 0)
        return show_settings();
    if (strcmp(cmd, "set") == 0)
        return need_root() ? 1 : set(argc - 2, argv + 2);
    if (strcmp(cmd, "undo") == 0)
        return need_root() ? 1 : undo();
    if (strcmp(cmd, "--version") == 0)
        return puts("voidtune " VERSION) < 0;
    if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0)
        return fputs(usage, stdout) < 0;
    fprintf(stderr, "voidtune: unknown command: %s\n\n%s", cmd, usage);
    return 2;
}
