#include "platform/miyoo_rumble.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_t       g_thread;
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cond  = PTHREAD_COND_INITIALIZER;
static int             g_running = 0;
static uint64_t        g_until_ns = 0;
static int             g_gpio_fd = -1;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void write_sysfs(const char *path, const char *val) {
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
        ssize_t n = write(fd, val, strlen(val));
        (void)n;
        close(fd);
    }
}

static void set_motor(int on) {
    if (g_gpio_fd < 0) return;
    lseek(g_gpio_fd, 0, SEEK_SET);
    /* Miyoo Mini / Mini Plus GPIO 48 rumble motor is active-low: 0 = ON, 1 = OFF */
    ssize_t n = write(g_gpio_fd, on ? "0" : "1", 1);
    (void)n;
}

static void *rumble_thread_fn(void *arg) {
    (void)arg;
    pthread_mutex_lock(&g_mutex);
    while (g_running) {
        uint64_t t = now_ns();
        if (g_until_ns > t) {
            set_motor(1);
            uint64_t rem = g_until_ns - t;
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_sec += (time_t)(rem / 1000000000ULL);
            ts.tv_nsec += (long)(rem % 1000000000ULL);
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&g_cond, &g_mutex, &ts);
            if (now_ns() >= g_until_ns) {
                g_until_ns = 0;
                set_motor(0);
            }
        } else {
            set_motor(0);
            pthread_cond_wait(&g_cond, &g_mutex);
        }
    }
    set_motor(0);
    pthread_mutex_unlock(&g_mutex);
    return NULL;
}

void miyoo_rumble_init(void) {
    if (g_running) return;
    if (access("/sys/class/gpio/gpio48/value", F_OK) != 0) {
        write_sysfs("/sys/class/gpio/export", "48");
    }
    write_sysfs("/sys/class/gpio/gpio48/direction", "out");
    g_gpio_fd = open("/sys/class/gpio/gpio48/value", O_WRONLY);
    set_motor(0);

    g_running = 1;
    g_until_ns = 0;
    if (pthread_create(&g_thread, NULL, rumble_thread_fn, NULL) != 0) {
        g_running = 0;
        if (g_gpio_fd >= 0) { close(g_gpio_fd); g_gpio_fd = -1; }
    }
}

void miyoo_rumble_shutdown(void) {
    if (!g_running) return;
    pthread_mutex_lock(&g_mutex);
    g_running = 0;
    g_until_ns = 0;
    pthread_cond_signal(&g_cond);
    pthread_mutex_unlock(&g_mutex);
    pthread_join(g_thread, NULL);
    if (g_gpio_fd >= 0) {
        set_motor(0);
        close(g_gpio_fd);
        g_gpio_fd = -1;
    }
}

void miyoo_rumble_trigger(int duration_ms) {
    if (!g_running || g_gpio_fd < 0 || duration_ms <= 0) return;
    if (duration_ms > 500) duration_ms = 500;
    uint64_t deadline = now_ns() + (uint64_t)duration_ms * 1000000ULL;
    pthread_mutex_lock(&g_mutex);
    if (deadline > g_until_ns) g_until_ns = deadline;
    pthread_cond_signal(&g_cond);
    pthread_mutex_unlock(&g_mutex);
}
