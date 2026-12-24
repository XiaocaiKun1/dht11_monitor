#ifndef SENSOR_H
#define SENSOR_H

struct sensor_sample {
    int humidity_integer;
    int humidity_decimal;
    int temperature_integer;
    int temperature_decimal;
};


int sensor_open(const char *device_path);
int sensor_read( struct sensor_sample *sample);
void sensor_close(void);

#endif