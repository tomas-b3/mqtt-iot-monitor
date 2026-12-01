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


#define TEMP_LIMIT      30.0   
#define HUM_LIMIT       80.0   
#define BATT_LIMIT      20     
#define INACTIVE_SEC    10

//one message
typedef struct {
    char   id[ID_LEN];
    double temperature;
    double humidity;
    int    battery;
    long   timestamp;
} Telemetry;

//last seen message
typedef struct {
    int    used;          //1
    char   id[ID_LEN];
    double temperature;
    double humidity;
    int    battery;
    long   timestamp;
    time_t last_seen;     
    int    temp_alert;    
    int    hum_alert;
    int    batt_alert;
    int    inactive;
} Device;

static volatile int running = 1; 
static struct mosquitto *mosq = NULL;
static FILE *log_file = NULL;
static Device devices[MAX_DEVICES];



// print a message with a timestamp to monitor.loggg
static void log_msg(const char *fmt, ...) 
{
    char stamp[16];
    char text[512];
    time_t now = time(NULL); //time now
    va_list args;

    strftime(stamp, sizeof(stamp), "%H:%M:%S", localtime(&now));

    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);

    printf("[%s] %s\n", stamp, text);
    fflush(stdout);

    if (log_file != NULL) {
        fprintf(log_file, "[%s] %s\n", stamp, text);
        fflush(log_file);
    }
}




// Returns 1 if the ID has only allowed characters and a valid length 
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

//check one message return NULL if valid and reason if invalid
static const char *parse_telemetry(const char *text, Telemetry *t) //!!!!!!!!!!!!!!!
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

//DEVICEs

//if id free, return pointer to it, else return NULL
static Device *find_device(const char *id)
{
    int free_index = -1;

    for (int i = 0; i < MAX_DEVICES; i++) {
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
    snprintf(devices[free_index].id, ID_LEN, "%s", id); //!!!!!!!!!!!!
    return &devices[free_index];
}



//Alerts
static void send_alert(const Device *d, const char *type, double value) //!!!!!!!!!!!!!!!!!!!!!!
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
}

//limit testing 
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


static void on_connect(struct mosquitto *m, void *userdata, int result) //when connected do this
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

static void on_subscribe(struct mosquitto *m, void *userdata, int mid,//when subscribed do this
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

static void on_disconnect(struct mosquitto *m, void *userdata, int rc) //when disconnected do this

{
    (void)m;
    (void)userdata;

    if (!running) {
        return;   
    }

    if (rc != 0) {
        log_msg("Connection lost (%s). Trying to reconnect...", mosquitto_strerror(rc));
    } else {
        log_msg("Disconnected from broker");
    }
}


static void on_message(struct mosquitto *m, void *userdata, //!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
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

    now = time(NULL); //from last to current mess
    since_last = (d->last_seen == 0) ? 0 : (long)(now - d->last_seen);
    d->last_seen = now;
    d->inactive = 0;

    d->temperature = t.temperature;
    d->humidity    = t.humidity;
    d->battery     = t.battery;
    d->timestamp   = t.timestamp;

    log_msg("Device: %s | Temperature: %.1f C | Humidity: %.1f %% | Battery: %d %% | Since last message: %ld s",
            d->id, d->temperature, d->humidity, d->battery, since_last);

    check_limits(d);
}

static void handle_sigint(int sig) //Ctrl + C
{
    (void)sig;
    running = 0;
}



static void check_inactive_devices(void)
{
    time_t now = time(NULL);//current time

    for (int i = 0; i < MAX_DEVICES; i++) {
        if (!devices[i].used || devices[i].last_seen == 0) {
            continue;
        }

        if (now - devices[i].last_seen >= INACTIVE_SEC && !devices[i].inactive) {
            devices[i].inactive = 1;
            log_msg("WARNING: %s has stopped sending data (no message for %ld s)",
                    devices[i].id, (long)(now - devices[i].last_seen));
        }
    }
}


static void show_help(const char *prog)
{
    printf("Usage: %s [-H host] [-P port] [-o file] [-h]\n", prog);
    printf("  -H host   MQTT broker address (default: %s)\n", DEFAULT_HOST);
    printf("  -P port   MQTT broker port (default: %d)\n", DEFAULT_PORT);
    printf("  -o file   write received messages and alerts to a file\n");
    printf("  -h        show this help\n");
}

static void print_summary(void)
{
    time_t now = time(NULL);
    int count = 0;

    printf("\nDevice summary (last known values):\n");

    for (int i = 0; i < MAX_DEVICES; i++) {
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

    //open log if -o
    if (log_name != NULL) {
        log_file = fopen(log_name, "w");
        if (log_file == NULL) {
            perror("Could not open log file");
            return EXIT_FAILURE;
        }
    }

    //start mosq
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
        check_inactive_devices();
    }

    /* 7. Clean shutdown, then show the summary */
    log_msg("Shutting down...");
    shutdown_all();
    print_summary();

    return EXIT_SUCCESS;
}