/* status.h - read-only hardware readings */
#ifndef STATUS_H
#define STATUS_H

#define MAX_READINGS 128
#define MAX_NOTES 8
#define NOTE_SIZE 200

typedef struct {
    char group[48];
    char label[48];
    char value[96];
} Reading;

typedef struct {
    Reading readings[MAX_READINGS];
    int count;
    char notes[MAX_NOTES][NOTE_SIZE]; /* things worth the user's attention */
    int note_count;
} Status;

/* CPU use is measured between calls; the first call waits 200 ms to have something to compare. */
void status_read(Status *st);

#endif
