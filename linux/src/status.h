/* status.h - read-only hardware readings */
#ifndef STATUS_H
#define STATUS_H

#include <stdbool.h>

#define MAX_READINGS 128
#define MAX_NOTES 8
#define NOTE_SIZE 200

typedef struct {
    char group[48];
    char label[48];
    char value[96];
    double level; /* 0 to 1 for "7 %" and "2.0 of 8.0 GiB", otherwise -1 */
} Reading;

typedef struct {
    char text[NOTE_SIZE];
    bool urgent; /* something is wrong right now, not just good to know */
} Note;

typedef struct {
    Reading readings[MAX_READINGS];
    int count;
    Note notes[MAX_NOTES];
    int note_count;
} Status;

/* CPU use is measured between calls; the first call waits 200 ms to have something to compare. */
void status_read(Status *st);

/* Adds a note for each running service that sets the same CPU settings as VOIDTUNE. It looks at
 * every process, so it is kept out of status_read, which runs every few seconds. */
void status_note_services(Status *st);

#endif
