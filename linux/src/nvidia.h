/* nvidia.h - NVIDIA readings through the driver's own library, loaded only if present */
#ifndef NVIDIA_H
#define NVIDIA_H

#include "status.h"

void nvidia_read(Status *st, void (*add)(Status *, const char *, const char *, const char *, ...));

#endif
