#include"uploader.h"
#include <mosquitto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BROKER_HOST "192.168.137.146"
#define BROKER_PORT 18883
#define MQTT_TOPIC  "imx6ull/dht11"

typedef struct publish_state {
    int connect_result;
    int publish_confirmed;
    int expected_mid;
} publish_state_t;

static struct mosquitto *gp_mosq = NULL;
static publish_state_t *gp_state = NULL;


static void on_connect(struct mosquitto *mosq, void *userdata, int rc)
{
    (void)mosq;

    publish_state_t *state = userdata;
    state->connect_result = rc;

    if (rc == 0) {
        printf("Connected to broker\n");
    } else {
        fprintf(stderr, "Broker rejected connection, rc=%d\n", rc);
    }
}

static void on_publish(struct mosquitto *mosq, void *userdata, int mid)
{
    (void)mosq;

    publish_state_t *state = userdata;
    if (mid == state->expected_mid) {
        state->publish_confirmed = 1;
        printf("Broker confirmed publish, mid=%d\n", mid);
    }
}

int uploader_init(void)
{
    gp_state = malloc(sizeof(publish_state_t));
    if (!gp_state) {
        fprintf(stderr, "Failed to allocate memory for publish state\n");
        uploader_close();
        return -1;
    }
    gp_state->connect_result = -1;
    gp_state->publish_confirmed = 0;
    gp_state->expected_mid = 0;

    // 初始化 Mosquitto 库
    int rc = mosquitto_lib_init();
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_lib_init: %s\n", mosquitto_strerror(rc));
        uploader_close();
        return -1;
    }

    // 创建一个新的 Mosquitto 客户端实例
    gp_mosq = mosquitto_new("imx6ullpro", true, gp_state);
    if (gp_mosq == NULL) 
    {
        fprintf(stderr, "mosquitto_new failed\n");
        uploader_close();
        return -1;
    } 

    mosquitto_connect_callback_set(gp_mosq, on_connect);
    mosquitto_publish_callback_set(gp_mosq, on_publish); 
    return 0;
}

int uploader_connect (void)
{ 
    int rc;
    gp_state->connect_result = -1;
    // 连接到 MQTT Broker
    rc = mosquitto_connect(gp_mosq, BROKER_HOST, BROKER_PORT, 60);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_connect: %s\n", mosquitto_strerror(rc));
        return -1;
    }

     /*
     * connect() 已发起连接。运行 loop() 等待 Broker 的连接回应。
     */
    int attempts = 0;
    while (gp_state->connect_result == -1 && attempts < 10) {
        rc = mosquitto_loop(gp_mosq, 1000, 1);
        if (rc != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Connection loop: %s\n", mosquitto_strerror(rc));
        }
        attempts++;
    }

    if (gp_state->connect_result != 0) {
        fprintf(stderr, "Connection was not accepted by broker\n");
        return -1;
    }
    return 0;
}

int uploader_publish(const char* payload) 
{
    gp_state->publish_confirmed = 0;
    int message_id;
    int rc = mosquitto_publish(
        gp_mosq,
        &message_id,
        MQTT_TOPIC,
        (int)strlen(payload),
        payload,
        1,      /* QoS 1 */
        false   /* 不保留消息 */
    );

    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_publish: %s\n", mosquitto_strerror(rc));
        return -1;
    }

    gp_state->expected_mid = message_id;

    /*
     * QoS 1 需要继续运行 loop()，等待发布确认回调。
     */
    int attempts = 0;
    while (!gp_state->publish_confirmed && attempts < 10) {
        rc = mosquitto_loop(gp_mosq, 1000, 1);
        if (rc != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Publish loop: %s\n", mosquitto_strerror(rc));
            return -1;
        }
        attempts++;
    }

    if (!gp_state->publish_confirmed) {
        fprintf(stderr, "Timed out waiting for publish confirmation\n");
        return -1;
    }

    
    return 0;
}

void uploader_close(void)
{
    if (gp_state) {
        free(gp_state);
        gp_state = NULL;
    }
    if (gp_mosq) {
        mosquitto_disconnect(gp_mosq);
        mosquitto_destroy(gp_mosq);
        gp_mosq = NULL;
    }
    mosquitto_lib_cleanup();
}


int uploader_reconnect(void)
{
    if (gp_mosq == NULL || gp_state == NULL) {
        return -1;
    }
     /* 清除上一次连接的结果 */
    gp_state->connect_result = -1;

    int rc = mosquitto_reconnect(gp_mosq);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_reconnect: %s\n",
                mosquitto_strerror(rc));
        return -1;
    }

    /*
     * reconnect() 发起连接后，仍然需要 loop()
     * 让库处理 Broker 返回的连接报文。
     */
    int attempts = 0;

    while (gp_state->connect_result == -1 && attempts < 10) {
        rc = mosquitto_loop(gp_mosq, 1000, 1);
        if (rc != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Reconnect loop: %s\n",
                    mosquitto_strerror(rc));
            return -1;
        }

        attempts++;
    }

    if (gp_state->connect_result != 0) {
        fprintf(stderr, "Reconnect was rejected by broker\n");
        return -1;
    }

    printf("Reconnected to broker\n");
    return 0;
}

int uploader_loop(void)
{
    int rc = mosquitto_loop(gp_mosq, 1000, 1);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_loop: %s\n", mosquitto_strerror(rc));
        return -1;
    }
    return 0;
}