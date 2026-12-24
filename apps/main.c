#include "sensor.h"
#include "store.h"
#include "uploader.h"
#include <stdio.h>
#include <unistd.h>
#include <time.h>

int main(void)
{
    //先把路径和设备名都自己写进去
    const char *device_path = "/dev/mydht11";
    const char *store_path = "data.csv";

    //打开传感器设备
    if(sensor_open(device_path) < 0)
    {
        perror("Failed to open dht11 device");
        return -1;
    }

    //打开存储文件
    if(store_open(store_path) < 0)
    {
        perror("Failed to open store file");
        sensor_close();
        return -1;
    }

    //初始化上传器
    if(uploader_init() < 0)
    {
        fprintf(stderr, "Failed to initialize uploader\n");
        store_close();
        sensor_close();
        return -1;
    }

    unsigned long sequence = 0;
    while(1)
    {
        time_t now = time(NULL);
        struct tm local_time;
        char timestamp[20];
        if(now == (time_t)-1 || localtime_r(&now, &local_time) == NULL ||
           strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S",
                    &local_time) == 0)
        {
            fprintf(stderr, "Failed to get or format current time\n");
            uploader_close();
            store_close();
            sensor_close();
            return 1;
        }

        struct sensor_sample sample;
        if(sensor_read(&sample) < 0)
        {
            fprintf(stderr, "Failed to read from dht11 device\n");
            sample.humidity_integer = 0;
            sample.humidity_decimal = 0;
            sample.temperature_integer = 0;
            sample.temperature_decimal = 0;

            if(store_append(sequence, timestamp, &sample, "read_error") < 0)
            {
                perror("Failed to write read error to store file");
                uploader_close();
                store_close();
                sensor_close();
                return 1;
            }
        }
        else
        {
             //根据温湿度值判断状态
            const char *status = "normal";
            if(sample.temperature_integer > 30 || sample.humidity_integer > 70)
            {
                status = "warning";
            }

            //将数据写入存储文件
            if(store_append(sequence, timestamp, &sample, status) < 0)
            {
                perror("Failed to write to store file");
                uploader_close();
                store_close();
                sensor_close();
                return 1;
            }

            //将数据上传到服务器
            char payload[256];
            snprintf(payload, sizeof(payload),
                     "{\"timestamp\": \"%s\", \"temperature\": %d.%2d, \"humidity\": %d.%2d, \"status\": \"%s\"}",
                     timestamp,
                     sample.temperature_integer,
                     sample.temperature_decimal,
                     sample.humidity_integer,
                     sample.humidity_decimal,
                     status);
            if(uploader_publish(payload) < 0)
            {
                fprintf(stderr, "Failed to publish data to server\n");
            }
        }
        sequence++;
        sleep(2);
    }
    //关闭文件
    store_close();
    sensor_close();
    uploader_close();
    return 0;
}
