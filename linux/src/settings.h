/* settings.h - the kernel settings VOIDTUNE can change, and undoing them */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#define VALUE_SIZE 64
#define MAX_CHOICES 16

typedef struct Setting Setting;

typedef struct {
    const char *id;
    const char *name;
    const char *help;
    const char *section;
} SettingInfo;

/* The nth setting this machine supports, or NULL past the end. */
const Setting *setting_at(int index);
const Setting *setting_find(const char *id);
SettingInfo setting_info(const Setting *s);

/* Allowed values right now. The kernel decides, so this can change with other settings. */
int setting_choices(const Setting *s, char out[MAX_CHOICES][VALUE_SIZE]);

/* Current value, or "mixed" when CPU cores differ. */
bool setting_current(const Setting *s, char out[VALUE_SIZE]);

/* Changes a setting until the next reboot. The first change records the original of every
 * setting. A partly failed change is rolled back. Needs root. */
bool setting_change(const Setting *s, const char *value, char *err, size_t err_size);

/* True when there is something to undo. */
bool settings_changed(void);

/* Restores every setting to its value from before the first change. Needs root. */
bool settings_undo(char *err, size_t err_size);

#endif
