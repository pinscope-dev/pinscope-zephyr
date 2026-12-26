/*
 * Pinscope on Zephyr: a small web page on port 80, reachable through the
 * device's Pinscope address, plus metrics and logs.
 */
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#ifdef CONFIG_SAMPLE_DEMO
#include <zephyr/drivers/sensor.h>
#endif
#include <zephyr/version.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_ip.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef CONFIG_WIFI
#include <zephyr/net/wifi_mgmt.h>
#endif
#ifdef CONFIG_BT
#include <zephyr/bluetooth/bluetooth.h>
#endif

#if defined(CONFIG_BOARD_W55RP20_PINSCOPE) || defined(CONFIG_BOARD_W55RP20_EVB_PICO) || \
    defined(CONFIG_BOARD_W5500_EVB_PICO2) || defined(CONFIG_BOARD_W6100_EVB_PICO2) || \
    defined(CONFIG_BOARD_W6300_EVB_PICO2)
#define UNIQUE_MAC 1
#endif

#ifdef CONFIG_SAMPLE_DEMO
#if defined(CONFIG_BOARD_W5500_EVB_PICO2)
#define DEMO_NAME "W5500-EVB-Pico2"
#define DEMO_CHIP "RP2350 + W5500"
#define DEMO_LINK "https://pinscope.dev/guides/w5500-evb-pico2-remote-access"
#elif defined(CONFIG_BOARD_W6100_EVB_PICO2)
#define DEMO_NAME "W6100-EVB-Pico2"
#define DEMO_CHIP "RP2350 + W6100"
#define DEMO_LINK "https://pinscope.dev/guides/w6100-evb-pico2-remote-access"
#elif defined(CONFIG_BOARD_W6300_EVB_PICO2)
#define DEMO_NAME "W6300-EVB-Pico2"
#define DEMO_CHIP "RP2350 + W6300"
#define DEMO_LINK "https://pinscope.dev/guides/w6300-evb-pico2-remote-access"
#else
#define DEMO_NAME "W55RP20-EVB-Pico"
#define DEMO_CHIP "RP2040 + W5500"
#define DEMO_LINK "https://pinscope.dev/guides/w55rp20-remote-access"
#endif
#ifndef DEMO_LINK
#define DEMO_LINK "https://pinscope.dev/zephyr"
#endif
#endif

#if defined(UNIQUE_MAC)
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/ethernet_mgmt.h>
#endif

#include "pinscope.h"

#if defined(UNIQUE_MAC)
/* Zephyr gives every WIZnet board the same MAC address (00:00:00:01:02:03), or
 * a new one at each start (W6300); make one from the board's unique ID, locally
 * administered, so two boards can share a LAN and keep their addresses. */
static void unique_mac(void)
{
    uint8_t id[8] = { 0 };
    struct ethernet_req_params params = { 0 };
    hwinfo_get_device_id(id, sizeof(id));
    params.mac_address.addr[0] = 0x02;
    memcpy(&params.mac_address.addr[1], &id[3], 5);
    struct net_if *iface = net_if_get_default();
    net_if_down(iface);
    net_mgmt(NET_REQUEST_ETHERNET_SET_MAC_ADDRESS, iface, &params, sizeof(params));
    net_if_up(iface);
}
#endif

/* The address and Pinscope's state, whenever they change: for bring-up. */
static void report(void *a, void *b, void *c)
{
    static const char *states[] = { "stopped", "connecting", "online", "rejected" };
    char last[96] = "";
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    for (;;) {
        char ip[NET_IPV4_ADDR_LEN] = "none", now[96];
        struct net_if *iface = net_if_get_default();
        struct in_addr *addr = iface ? net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED) : NULL;
        if (addr) {
            net_addr_ntop(AF_INET, addr, ip, sizeof(ip));
        }
#ifdef CONFIG_SAMPLE_DEMO
        snprintf(now, sizeof(now), "link %s, address %s, pinscope %s", iface && net_if_is_up(iface) ? "up" : "down",
                 addr ? "by DHCP" : "none", states[pinscope_state()]);
#else
        snprintf(now, sizeof(now), "link %s, ip %s, pinscope %s", iface && net_if_is_up(iface) ? "up" : "down", ip,
                 states[pinscope_state()]);
#endif
        if (strcmp(now, last)) {
            printk("status: %s %s\n", now, pinscope_url());
            strcpy(last, now);
        }
        k_sleep(K_SECONDS(1));
    }
}
K_THREAD_DEFINE(report_thread, 1024, report, NULL, NULL, NULL, 10, 0, 1000);

static atomic_t visits;

#ifdef CONFIG_SAMPLE_DEMO
/* Something to graph in the demo: uptime and page visits, every 30 s, and a line now and then. */
static void metrics(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
#if DT_HAS_ALIAS(die_temp0) && DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(die_temp0))
    const struct device *temp = DEVICE_DT_GET(DT_ALIAS(die_temp0));
#endif
    k_thread_runtime_stats_t then = { 0 }, now;
    k_thread_runtime_stats_all_get(&then);
    for (int n = 0;; n++) {
        k_sleep(K_SECONDS(30));
        /* CPU load: the share of cycles not spent idle since the last report. */
        if (k_thread_runtime_stats_all_get(&now) == 0 && now.execution_cycles > then.execution_cycles) {
            pinscope_metric("cpu_load", 100.0 * (double)(now.total_cycles - then.total_cycles) /
                                            (double)(now.execution_cycles - then.execution_cycles));
            then = now;
        }
#if DT_HAS_ALIAS(die_temp0) && DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(die_temp0))
        struct sensor_value t;
        if (device_is_ready(temp) && sensor_sample_fetch(temp) == 0 &&
            sensor_channel_get(temp, SENSOR_CHAN_DIE_TEMP, &t) == 0) {
            pinscope_metric("chip_temp_c", sensor_value_to_double(&t));
        }
#endif
        pinscope_metric("uptime_min", (double)k_uptime_get() / 60000.0);
        pinscope_metric("page_visits", (double)atomic_get(&visits));
        if (n % 20 == 0) {
            printk("demo: up %lld min, %ld page visits\n", k_uptime_get() / 60000, (long)atomic_get(&visits));
        }
    }
}
K_THREAD_DEFINE(metrics_thread, 1536, metrics, NULL, NULL, NULL, 12, 0, 5000);
#endif

static void serve(void)
{
    int server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(80) };
    int one = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind(server, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(server, 2) != 0) {
        printk("cannot listen on port 80\n");
        return;
    }
    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client < 0) {
            continue;
        }
        static char request[1024], page[1400];
        /* Read the whole request: closing with unread bytes resets the
         * connection, and the reply would be lost. */
        size_t got = 0;
        while (got < sizeof(request) - 1) {
            int n = (int)recv(client, request + got, sizeof(request) - 1 - got, 0);
            if (n <= 0) {
                break;
            }
            got += (size_t)n;
            request[got] = '\0';
            if (strstr(request, "\r\n\r\n")) {
                break;
            }
        }
        /* For testing crash reports: a NULL write, like a real bug. */
        if (!strncmp(request, "GET /crash ", 11)) {
            printk("crashing on purpose\n");
            k_msleep(500); /* time for the line to reach the server */
            *(volatile uint32_t *)0 = 0xdead;
        }
        long seen = (long)atomic_inc(&visits) + 1;
#ifdef CONFIG_SAMPLE_DEMO
        long long up = k_uptime_get() / 1000;
        printk("page: visit %ld\n", seen);
        int body = snprintf(page, sizeof(page),
            "<!doctype html><meta name=viewport content='width=device-width'><title>" DEMO_NAME " on Zephyr</title>"
            "<style>body{font:16px/1.5 ui-monospace,Menlo,monospace;margin:2rem auto;max-width:36rem;padding:0 1rem;"
            "background:#f6f4ee;color:#17191c}h1{font:600 1.6rem system-ui,sans-serif;margin:.2rem 0 1rem}"
            "table{border-collapse:collapse;width:100%%;border:2px solid #17191c}td{border:1px solid #17191c;padding:.4rem .6rem}"
            "td:first-child{color:#63676d;width:40%%}small{color:#c8352b}a{color:#1f4fa8}</style>"
            "<small>[01] LIVE DEVICE</small><h1>Hello from a WIZnet " DEMO_NAME "</h1>"
            "<p>This page is served by the board itself, over wired Ethernet, from behind an ordinary router. "
            "No port is open: the board keeps one outbound connection to Pinscope.</p><table>"
            "<tr><td>Board</td><td>%s</td></tr><tr><td>Chip</td><td>" DEMO_CHIP "</td></tr>"
            "<tr><td>Zephyr</td><td>%s</td></tr><tr><td>Up for</td><td>%lld h %lld min</td></tr>"
            "<tr><td>Visits since boot</td><td>%ld</td></tr></table>"
            "<p><a href='" DEMO_LINK "'>How it is set up</a></p>",
            CONFIG_BOARD, KERNEL_VERSION_STRING, up / 3600, (up / 60) % 60, seen);
#else
        int body = snprintf(page, sizeof(page),
                            "<!doctype html><title>%s</title><h1>Hello from %s</h1><p>Up for %lld s.</p>",
                            CONFIG_BOARD, CONFIG_BOARD, k_uptime_get() / 1000);
        ARG_UNUSED(seen);
#endif
        char head[128];
        int n = snprintf(head, sizeof(head),
                         "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", body);
        send(client, head, n, 0);
        send(client, page, body, 0);
        close(client);
    }
}

int main(void)
{
#ifdef CONFIG_BT
    bt_enable(NULL); /* the random generator for the keys is behind it */
#endif
#if defined(UNIQUE_MAC)
    unique_mac();
#endif
#ifdef CONFIG_WIFI
    struct wifi_connect_req_params wifi = {
        .ssid = (const uint8_t *)CONFIG_SAMPLE_WIFI_SSID,
        .ssid_length = sizeof(CONFIG_SAMPLE_WIFI_SSID) - 1,
        .psk = (const uint8_t *)CONFIG_SAMPLE_WIFI_PSK,
        .psk_length = sizeof(CONFIG_SAMPLE_WIFI_PSK) - 1,
        .security = WIFI_SECURITY_TYPE_PSK,
        .channel = WIFI_CHANNEL_ANY,
        .band = WIFI_FREQ_BAND_2_4_GHZ,
    };
    net_mgmt(NET_REQUEST_WIFI_CONNECT, net_if_get_default(), &wifi, sizeof(wifi));
#endif
    serve();
    return 0;
}
