// main.c - MQTT IoT telemetry monitor
//
// How to run (each command in its own terminal):
//   ./iot_monitor -H localhost -P 1883 -o monitor.log
//   python mqtt_simulator.py
//   mosquitto_sub -h localhost -t 'iot/devices/+/alert' -v

#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <mosquitto.h>
#include <cjson/cJSON.h>

#define TELEMETRY_TOPIC "iot/devices/+/telemetry"
#define DEFAULT_HOST    "localhost"
#define DEFAULT_PORT    1883
#define KEEPALIVE_SEC   60
#define MAX_DEVICES     32
#define ID_LEN          64
#define ID_CHARS        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"

/* Alert limits */
#define TEMP_LIMIT      30.0   /* degrees Celsius */
#define HUM_LIMIT       80.0   /* percent */
#define BATT_LIMIT      20     /* percent */

/* One message after it has been checked */
typedef struct {
    char   id[ID_LEN];
    double temperature;
    double humidity;
    int    battery;
    long   timestamp;
} Telemetry;

/* Last known state of one device */
typedef struct {
    int    used;          /* 1 = this slot holds a device */
    char   id[ID_LEN];
    double temperature;
    double humidity;
    int    battery;
    long   timestamp;
    time_t last_seen;     /* local time when the last message arrived, 0 = never */
    int    temp_alert;    /* 1 = alert already sent, value still too high */
    int    hum_alert;
    int    batt_alert;
} Device;

static volatile sig_atomic_t running = 1;
static struct mosquitto *mosq = NULL;
static FILE *log_file = NULL;
static Device devices[MAX_DEVICES];

/* ---------- Printing and logging ---------- */

/* Prints a line with the time to the screen and to the log file (if -o is used) */
static void log_msg(const char *fmt, ...)
{
    char stamp[16];
    char text[512];
    time_t now = time(NULL);
    struct tm tm_now;
    va_list args;

    localtime_r(&now, &tm_now);
    strftime(stamp, sizeof stamp, "%H:%M:%S", &tm_now);

    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);

    printf("[%s] %s\n", stamp, text);
    fflush(stdout);

    if (log_file != NULL) {
        fprintf(log_file, "[%s] %s\n", stamp, text);
        fflush(log_file);
    }
}

/* ---------- Checking the JSON message ---------- */

/* Returns 1 if the ID has only allowed characters and a valid length */
static int valid_id(const char *id)
{
    size_t len = strlen(id);

    return len > 0 && len < ID_LEN && strspn(id, ID_CHARS) == len;
}

/* Reads a number field. Returns 1 if the field exists and is a finite number. */
static int get_number(const cJSON *root, const char *name, double *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, name);

    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble)) {
        return 0;
    }
    *out = item->valuedouble;
    return 1;
}

/*
 * Parses and checks one message.
 * Returns NULL if everything is fine, otherwise a short description of the problem.
 */
static const char *parse_telemetry(const char *text, Telemetry *t)
{
    cJSON *root = cJSON_Parse(text);
    cJSON *id;
    double batt = 0.0;
    double ts = 0.0;
    const char *reason = NULL;

    if (root == NULL) {
        return "invalid JSON";
    }

    id = cJSON_GetObjectItemCaseSensitive(root, "device_id");

    if (!cJSON_IsString(id) || !valid_id(id->valuestring)) {
        reason = "missing or invalid device_id";
    } else if (!get_number(root, "temperature", &t->temperature)) {
        reason = "missing or invalid temperature";
    } else if (!get_number(root, "humidity", &t->humidity) ||
               t->humidity < 0.0 || t->humidity > 100.0) {
        reason = "missing or invalid humidity (must be 0-100)";
    } else if (!get_number(root, "battery", &batt) ||
               batt < 0.0 || batt > 100.0 || batt != floor(batt)) {
        reason = "missing or invalid battery (whole number 0-100)";
    } else if (!get_number(root, "timestamp", &ts) || ts < 0.0) {
        reason = "missing or invalid timestamp";
    } else {
        snprintf(t->id, ID_LEN, "%s", id->valuestring);
        t->battery = (int)batt;
        t->timestamp = (long)ts;
    }

    cJSON_Delete(root);
    return reason;
}

/* ---------- Device list ---------- */

/* Finds a device by ID. If it does not exist, uses the first free slot. */
static Device *find_device(const char *id)
{
    int i;
    int free_index = -1;

    for (i = 0; i < MAX_DEVICES; i++) {
        if (devices[i].used && strcmp(devices[i].id, id) == 0) {
            return &devices[i];
        }
        if (!devices[i].used && free_index < 0) {
            free_index = i;
        }
    }

    if (free_index < 0) {
        return NULL;
    }

    memset(&devices[free_index], 0, sizeof devices[free_index]);
    devices[free_index].used = 1;
    snprintf(devices[free_index].id, ID_LEN, "%s", id);
    return &devices[free_index];
}

/* ---------- Alerts ---------- */

/* Sends one alert to iot/devices/<id>/alert */
static void send_alert(const Device *d, const char *type, double value)
{
    char topic[128];
    char payload[256];
    int rc;

    snprintf(topic, sizeof topic, "iot/devices/%s/alert", d->id);
    snprintf(payload, sizeof payload,
             "{\"device_id\":\"%s\",\"alert\":\"%s\",\"value\":%.2f,\"timestamp\":%ld}",
             d->id, type, value, d->timestamp);

    rc = mosquitto_publish(mosq, NULL, topic, (int)strlen(payload),
                           payload, 1, false);
    if (rc != MOSQ_ERR_SUCCESS) {
        log_msg("ERROR: could not publish to %s: %s", topic, mosquitto_strerror(rc));
    } else {
        log_msg("Alert sent: %s -> %s", topic, payload);
    }
}

/*
 * Checks the three limits.
 * An alert is sent only when a value goes over its limit.
 * While it stays over the limit, no new alert is sent.
 */
static void check_limits(Device *d)
{
    if (d->temperature > TEMP_LIMIT) {
        if (!d->temp_alert) {
            log_msg("WARNING: %s - high temperature (%.1f C)", d->id, d->temperature);
            send_alert(d, "HIGH_TEMPERATURE", d->temperature);
            d->temp_alert = 1;
        }
    } else {
        d->temp_alert = 0;
    }

    if (d->humidity > HUM_LIMIT) {
        if (!d->hum_alert) {
            log_msg("WARNING: %s - high humidity (%.1f %%)", d->id, d->humidity);
            send_alert(d, "HIGH_HUMIDITY", d->humidity);
            d->hum_alert = 1;
        }
    } else {
        d->hum_alert = 0;
    }

    if (d->battery < BATT_LIMIT) {
        if (!d->batt_alert) {
            log_msg("WARNING: %s - low battery (%d %%)", d->id, d->battery);
            send_alert(d, "LOW_BATTERY", (double)d->battery);
            d->batt_alert = 1;
        }
    } else {
        d->batt_alert = 0;
    }
}

/* ---------- MQTT callbacks ---------- */

/* After connecting (also after a reconnect) subscribe to telemetry */
static void on_connect(struct mosquitto *m, void *userdata, int result)
{
    int mid = 0;
    int rc;

    (void)userdata;

    if (result != 0) {
        log_msg("Connection refused: %s", mosquitto_connack_string(result));
        return;
    }

    log_msg("Connected to broker");

    rc = mosquitto_subscribe(m, &mid, TELEMETRY_TOPIC, 0);
    if (rc != MOSQ_ERR_SUCCESS) {
        log_msg("ERROR: subscribe failed: %s", mosquitto_strerror(rc));
    }
}

/* The broker says if it accepted the subscription */
static void on_subscribe(struct mosquitto *m, void *userdata, int mid,
                         int qos_count, const int *granted_qos)
{
    (void)m;
    (void)userdata;
    (void)mid;

    if (qos_count > 0 && (granted_qos[0] & 0x80)) {
        log_msg("ERROR: broker rejected subscription to %s", TELEMETRY_TOPIC);
    } else {
        log_msg("Subscription active: %s", TELEMETRY_TOPIC);
    }
}

/* Connection lost. The library tries to reconnect by itself. */
static void on_disconnect(struct mosquitto *m, void *userdata, int rc)
{
    (void)m;
    (void)userdata;

    if (!running) {
        return;   /* Ctrl+C was pressed, this is expected */
    }

    if (rc != 0) {
        log_msg("Connection lost (%s). Trying to reconnect...", mosquitto_strerror(rc));
    } else {
        log_msg("Disconnected from broker");
    }
}

/* A telemetry message arrived */
static void on_message(struct mosquitto *m, void *userdata,
                       const struct mosquitto_message *msg)
{
    char *text;
    const char *reason;
    Telemetry t;
    Device *d;
    time_t now;
    long since_last;

    (void)m;
    (void)userdata;

    if (msg->payloadlen <= 0) {
        log_msg("Empty message from %s, skipped", msg->topic);
        return;
    }

    /* MQTT payload has no end-of-string mark, so we copy it and add one */
    text = malloc((size_t)msg->payloadlen + 1);
    if (text == NULL) {
        log_msg("ERROR: out of memory");
        return;
    }
    memcpy(text, msg->payload, (size_t)msg->payloadlen);
    text[msg->payloadlen] = '\0';

    memset(&t, 0, sizeof t);
    reason = parse_telemetry(text, &t);
    free(text);

    if (reason != NULL) {
        log_msg("Invalid message from %s: %s", msg->topic, reason);
        return;
    }

    d = find_device(t.id);
    if (d == NULL) {
        log_msg("Too many devices (max %d), skipped: %s", MAX_DEVICES, t.id);
        return;
    }

    /* Seconds since the previous message from this device (0 for the first one) */
    now = time(NULL);
    since_last = (d->last_seen == 0) ? 0 : (long)(now - d->last_seen);
    d->last_seen = now;

    d->temperature = t.temperature;
    d->humidity    = t.humidity;
    d->battery     = t.battery;
    d->timestamp   = t.timestamp;

    log_msg("Device: %s | Temperature: %.1f C | Humidity: %.1f %% | Battery: %d %% | Since last message: %ld s",
            d->id, d->temperature, d->humidity, d->battery, since_last);

    check_limits(d);
}

/* ---------- Ctrl+C ---------- */

/* Signal handler: only sets a flag */
static void handle_sigint(int sig)
{
    (void)sig;
    running = 0;
}

/* ---------- Help, summary and cleanup ---------- */

static void show_help(const char *prog)
{
    printf("Usage: %s [-H host] [-P port] [-o file] [-h]\n", prog);
    printf("  -H host   MQTT broker address (default: %s)\n", DEFAULT_HOST);
    printf("  -P port   MQTT broker port (default: %d)\n", DEFAULT_PORT);
    printf("  -o file   write received messages and alerts to a file\n");
    printf("  -h        show this help\n");
}

/* Prints the last known values of every device */
static void print_summary(void)
{
    time_t now = time(NULL);
    int i;
    int count = 0;

    printf("\nDevice summary (last known values):\n");

    for (i = 0; i < MAX_DEVICES; i++) {
        if (!devices[i].used) {
            continue;
        }
        count++;
        printf("  %-12s Temp: %.1f C | Humidity: %.1f %% | Battery: %d %% | Last seen: %ld s ago\n",
               devices[i].id, devices[i].temperature, devices[i].humidity,
               devices[i].battery, (long)(now - devices[i].last_seen));
    }

    if (count == 0) {
        printf("  No devices were seen.\n");
    }
}

/* Stops MQTT and frees the library and the log file */
static void shutdown_all(void)
{
    if (mosq != NULL) {
        mosquitto_disconnect(mosq);
        mosquitto_loop_stop(mosq, false);
        mosquitto_destroy(mosq);
        mosq = NULL;
    }
    mosquitto_lib_cleanup();

    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    const char *host = DEFAULT_HOST;
    int port = DEFAULT_PORT;
    const char *log_name = NULL;
    char client_id[64];
    struct sigaction sa;
    char *end;
    long port_value;
    int opt;
    int rc;

    /* 1. Read command-line options */
    while ((opt = getopt(argc, argv, "H:P:o:h")) != -1) {
        switch (opt) {
        case 'H':
            host = optarg;
            break;

        case 'P':
            port_value = strtol(optarg, &end, 10);
            if (*end != '\0' || port_value < 1 || port_value > 65535) {
                fprintf(stderr, "Invalid port: %s\n", optarg);
                return EXIT_FAILURE;
            }
            port = (int)port_value;
            break;

        case 'o':
            log_name = optarg;
            break;

        case 'h':
            show_help(argv[0]);
            return EXIT_SUCCESS;

        default:
            show_help(argv[0]);
            return EXIT_FAILURE;
        }
    }

    /* 2. Open log file (new file each run) */
    if (log_name != NULL) {
        log_file = fopen(log_name, "w");
        if (log_file == NULL) {
            perror("Could not open log file");
            return EXIT_FAILURE;
        }
    }

    /* 3. Start libmosquitto and set up Ctrl+C */
    mosquitto_lib_init();

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) != 0) {
        perror("Could not set up Ctrl+C handler");
        shutdown_all();
        return EXIT_FAILURE;
    }

    /* 4. Create the MQTT client and set callbacks */
    snprintf(client_id, sizeof client_id, "iot_monitor_%ld", (long)getpid());
    mosq = mosquitto_new(client_id, true, NULL);
    if (mosq == NULL) {
        fprintf(stderr, "Could not create MQTT client\n");
        shutdown_all();
        return EXIT_FAILURE;
    }

    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_subscribe_callback_set(mosq, on_subscribe);
    mosquitto_disconnect_callback_set(mosq, on_disconnect);
    mosquitto_message_callback_set(mosq, on_message);
    mosquitto_reconnect_delay_set(mosq, 1, 30, false);

    /* 5. Connect in the background and start the network thread */
    log_msg("Connecting to %s:%d ...", host, port);

    rc = mosquitto_connect_async(mosq, host, port, KEEPALIVE_SEC);
    if (rc != MOSQ_ERR_SUCCESS) {
        log_msg("ERROR while connecting: %s", mosquitto_strerror(rc));
        shutdown_all();
        return EXIT_FAILURE;
    }

    rc = mosquitto_loop_start(mosq);
    if (rc != MOSQ_ERR_SUCCESS) {
        log_msg("ERROR starting MQTT loop: %s", mosquitto_strerror(rc));
        shutdown_all();
        return EXIT_FAILURE;
    }

    log_msg("Monitor is running. Press Ctrl+C to stop.");

    /* 6. Main thread waits for Ctrl+C */
    while (running) {
        sleep(1);
    }

    /* 7. Clean shutdown, then show the summary */
    log_msg("Shutting down...");
    shutdown_all();
    print_summary();

    return EXIT_SUCCESS;
}