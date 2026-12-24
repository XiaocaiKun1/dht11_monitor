#include "sensor.h"
#include <fcntl.h>
#include <unistd.h>


static int dht11_fd = -1;

int sensor_open(const char *device_path)
{
    dht11_fd = open(device_path, O_RDONLY);
    if(dht11_fd < 0)
    {
        return -1;
    }
    return 0;
}

int sensor_read(struct sensor_sample *sample)
{
    unsigned char buf[4] = {0};
    int ret = read(dht11_fd, buf, 4);
    if(ret != 4)
    {
        return -1;
    }
    sample->humidity_integer = buf[0];
    sample->humidity_decimal = buf[1];
    sample->temperature_integer = buf[2];
    sample->temperature_decimal = buf[3];
    return 0;
}

void sensor_close(void)
{
    if(dht11_fd >= 0)
    {
        close(dht11_fd);
        dht11_fd = -1;
    }
}