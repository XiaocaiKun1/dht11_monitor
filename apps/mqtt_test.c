#include <mosquitto.h>

#include <stdio.h>
#include <string.h>

#define BROKER_HOST "192.168.137.75"
#define BROKER_PORT 18883
#define MQTT_TOPIC  "imx6ull/dht11"

struct publish_state {
    int connect_result;
    int publish_confirmed;
};

static void on_connect(struct mosquitto *mosq, void *userdata, int rc)
{
    (void)mosq;

    struct publish_state *state = userdata;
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
    (void)mid;

    struct publish_state *state = userdata;
    state->publish_confirmed = 1;
    printf("Broker confirmed the publish\n");
}

static int publish_test_message(struct mosquitto *mosq,
                                struct publish_state *state)
{
    const char *payload =
        "{\"device_id\":\"imx6ull-01\","
        "\"temperature\":26.3,"
        "\"humidity\":20.0,"
        "\"status\":\"normal\"}";

    int rc = mosquitto_connect(mosq, BROKER_HOST, BROKER_PORT, 60);
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_connect: %s\n", mosquitto_strerror(rc));
        return 1;
    }

    /*
     * connect() 已发起连接。运行 loop() 等待 Broker 的连接回应。
     */
    int attempts = 0;
    while (state->connect_result == -1 && attempts < 10) {
        rc = mosquitto_loop(mosq, 1000, 1);
        if (rc != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Connection loop: %s\n", mosquitto_strerror(rc));
            return 1;
        }
        attempts++;
    }

    if (state->connect_result != 0) {
        fprintf(stderr, "Connection was not accepted by broker\n");
        return 1;
    }

    int message_id;
    rc = mosquitto_publish(
        mosq,
        &message_id,
        MQTT_TOPIC,
        (int)strlen(payload),
        payload,
        1,      /* QoS 1 */
        false   /* 不保留消息 */
    );

    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_publish: %s\n", mosquitto_strerror(rc));
        return 1;
    }

    /*
     * QoS 1 需要继续运行 loop()，等待发布确认回调。
     */
    attempts = 0;
    while (!state->publish_confirmed && attempts < 10) {
        rc = mosquitto_loop(mosq, 1000, 1);
        if (rc != MOSQ_ERR_SUCCESS) {
            fprintf(stderr, "Publish loop: %s\n", mosquitto_strerror(rc));
            return 1;
        }
        attempts++;
    }

    if (!state->publish_confirmed) {
        fprintf(stderr, "Timed out waiting for publish confirmation\n");
        return 1;
    }

    printf("Published to %s\n", MQTT_TOPIC);
    return 0;
}

int main(void)
{
    struct publish_state state = {
        .connect_result = -1,
        .publish_confirmed = 0
    };

    int result = 1;
    int rc = mosquitto_lib_init();
    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "mosquitto_lib_init: %s\n", mosquitto_strerror(rc));
        return 1;
    }

    struct mosquitto *mosq =
        mosquitto_new("imx6ull-c-demo", true, &state);

    if (mosq == NULL) {
        fprintf(stderr, "mosquitto_new failed\n");
    } else {
        mosquitto_connect_callback_set(mosq, on_connect);
        mosquitto_publish_callback_set(mosq, on_publish);

        result = publish_test_message(mosq, &state);

        if (result == 0) {
            mosquitto_disconnect(mosq);
        }

        mosquitto_destroy(mosq);
    }

    mosquitto_lib_cleanup();
    return result;
}