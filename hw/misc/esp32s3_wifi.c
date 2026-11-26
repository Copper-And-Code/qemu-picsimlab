/*
 * ESP32-S3 WiFi MAC: the ESP32-C3 model (esp32c3_wifi.c), whose register
 * layout and RX header the S3's MAC shares, built into the Xtensa library
 * next to the ESP32's own esp32_wifi.c. It registers as esp32s3_wifi, a
 * subclass of esp32_wifi, and answers the shared AP code (esp32_wifi_ap.c)
 * through the send_frame / frame_delivered hooks, its two functions renamed
 * here so they do not clash with the ESP32's.
 *
 * Copper and Code, 2026. GPL-2.0-or-later, as the files it builds on.
 */
#define ESP32C3_WIFI_FOR_S3 1
#define TYPE_ESP32S3_WIFI "esp32s3_wifi"
#define Esp32_sendFrame esp32s3_wifi_send_frame
#define Esp32_WLAN_frame_delivered esp32s3_wifi_frame_delivered
#include "esp32c3_wifi.c"
