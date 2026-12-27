#include "sensor.h"
#include "store.h"
#include "uploader.h"
#include "config.h"
#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

#define BUFFER_SIZE 10

typedef struct upload_data{
    unsigned long sequence;
    char timestamp[20];
    struct sensor_sample sample;
    char status[16];
} upload_data_t;

static atomic_bool stop_requested = false;

//采集线程写入环形缓冲区，上传线程按顺序取出记录
static upload_data_t data_buffer[BUFFER_SIZE];
static int head, tail;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

//以下队列函数由调用方持有 mutex 时调用
static void push(const upload_data_t data);
static int is_empty(void);
static void pop(void);
static int is_full(void);
static upload_data_t get();

//初始化函数
static int init(void);
//dht11数据采集线程
static void *sensor_thread(void *arg);
//上传线程
static void *upload_thread(void *arg);
//回收资源
static void cleanup(void);

int main(void)
{
    if(init())
    {
        return -1;
    }

    pthread_t sensor_tid, upload_tid;
    int ret;
    //创建两个线程
    ret = pthread_create(&sensor_tid, NULL, sensor_thread, NULL);
    if(ret != 0)
    {
        fprintf(stderr, "Failed to create sensor thread: %s\n",
                strerror(ret));
        cleanup();
        return -1;
    }
    ret = pthread_create(&upload_tid, NULL, upload_thread, NULL);
    if(ret != 0)
    {
        fprintf(stderr, "Failed to create upload thread: %s\n",
                strerror(ret));
        atomic_store(&stop_requested, true);
        pthread_join(sensor_tid, NULL);
        cleanup();
        return -1;
    }

    //等待线程结束
    pthread_join(sensor_tid, NULL);
    pthread_join(upload_tid, NULL);
    
    //关闭文件
    cleanup();
    return 0;
}

//以下队列操作在 mutex 保护下执行
static void push(const upload_data_t data)
{
    data_buffer[head] = data;
    head = (head + 1) % BUFFER_SIZE;
}
static int is_empty(void)
{
    return (head == tail);
}
static void pop(void)
{
    tail = (tail + 1) % BUFFER_SIZE;
}
static int is_full(void)
{
    return ((head + 1) % BUFFER_SIZE == tail);
}

static upload_data_t get()
{
    upload_data_t data = data_buffer[tail];
    return data;
}

//初始化函数
static int init(void)
{
    //先把路径和设备名都自己写进去
    const char *device_path = SENSOR_DEVICE_PATH;
    const char *store_path = DATA_FILE_PATH;
   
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
    return 0;
}

//dht11数据采集线程
static void *sensor_thread(void *arg)
{
    unsigned long sequence = 0;
    while(!atomic_load(&stop_requested))
    {
        time_t now = time(NULL);
        struct tm local_time;
        char timestamp[20];
        if(now == (time_t)-1 || localtime_r(&now, &local_time) == NULL ||
           strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S",
                    &local_time) == 0)
        {
            fprintf(stderr, "Failed to get or format current time\n");
            atomic_store(&stop_requested, true);
            return NULL;
        }

        struct sensor_sample sample;
        //读取传感器数据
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
                atomic_store(&stop_requested, true);
                return NULL;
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
                atomic_store(&stop_requested, true);
                return NULL;
            }

            //准备一条待上传记录
            upload_data_t data;
            data.sequence = sequence;
            strncpy(data.timestamp, timestamp, sizeof(data.timestamp));
            data.sample = sample;
            strncpy(data.status, status, sizeof(data.status));

            pthread_mutex_lock(&mutex);
            if(!is_full())
                push(data);
            pthread_mutex_unlock(&mutex);
            
        }
        sequence++;
        sleep(2);
    }
    return NULL;
}

//上传线程
static void *upload_thread(void *arg)
{
    int mqtt_connected = 0;
    while(!atomic_load(&stop_requested))
    {
        if(uploader_connect() < 0)
        {
            sleep(1);
            continue;
        }
        else
        {
            mqtt_connected = 1;
            break;
        }
    }
    
    //加入标志位，判断是否需要重新连接
    while(!atomic_load(&stop_requested))
    {
        if(mqtt_connected)
        {
            //连接成功，上传数据
            //上传失败，mqtt_connected=false
            char payload[256];
            //从环形缓冲区取出一条记录，解锁后再发布
            upload_data_t data;
            pthread_mutex_lock(&mutex);
            if(is_empty())
            {
                pthread_mutex_unlock(&mutex);
                //队列暂时为空时短暂等待后重新检查
                sleep(1);
                if(uploader_loop() < 0)
                {
                    fprintf(stderr, "Failed to reconnect to MQTT broker\n");
                    mqtt_connected = 0;
                }
                continue;
            }

            //从环形缓冲区读取数据
            data = get();
            pthread_mutex_unlock(&mutex);

            snprintf(payload, sizeof(payload),
                        "{\"sequence\": %lu, \"timestamp\": \"%s\", \"temperature\": %d.%d, \"humidity\": %d.%d, \"status\": \"%s\"}",
                        data.sequence,
                        data.timestamp,
                        data.sample.temperature_integer,
                        data.sample.temperature_decimal,
                        data.sample.humidity_integer,
                        data.sample.humidity_decimal,
                        data.status);
            
            if(uploader_publish(payload) < 0)
            {
                mqtt_connected = 0;
                fprintf(stderr, "Failed to publish data to server\n");
            }
            else
            {
                pthread_mutex_lock(&mutex);
                pop();
                pthread_mutex_unlock(&mutex);
            }
            
        }
        else
        {
            //尝试重新连接
            if(uploader_reconnect())
            {
                fprintf(stderr, "Failed to reconnect to MQTT broker\n");
                sleep(1);
                continue;
            }
            mqtt_connected = 1;
        }

    }
    return NULL;
}


static void cleanup(void)
{
    //资源由 main 在两个线程退出后统一释放
    store_close();
    sensor_close();
    uploader_close();
    pthread_mutex_destroy(&mutex);
}
