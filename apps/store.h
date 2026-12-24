#ifndef STORE_H
#define STORE_H

#include "sensor.h"



int store_open(const char *path);
int store_append(unsigned long sequence,
                 const char *timestamp,
                 const struct sensor_sample *sample,
                 const char *status);
void store_close(void);

#endif
