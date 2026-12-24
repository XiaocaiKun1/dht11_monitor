#include "store.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>

static int store_fd = -1;
int store_open(const char *path)
{
    store_fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if(store_fd < 0)
    {
        return -1;
    }
    return 0;
}

int store_append(unsigned long sequence,
                 const char *timestamp,
                 const struct sensor_sample *sample,
                 const char *status)
{
    char buf[128] = {0};
    int len = snprintf(buf, sizeof(buf), "%lu,%s,%d.%d,%d.%d,%s\n",
                       sequence,
                       timestamp,
                       sample->humidity_integer,
                       sample->humidity_decimal,
                       sample->temperature_integer,
                       sample->temperature_decimal,
                       status);
    if(len < 0 || len >= sizeof(buf))
    {
        return -1;
    }
    int ret = write(store_fd, buf, len);
    if(ret != len)
    {
        return -1;
    }
    return 0;
}

void store_close(void)
{
    if(store_fd >= 0)
    {
        close(store_fd);
        store_fd = -1;
    }
}
