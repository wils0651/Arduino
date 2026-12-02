// WiFi network the remote joins (must be the same network as the lights). Edit, then re-upload.
#pragma once

#define WIFI_SSID     "RockPile2"
#define WIFI_PASSWORD "jeanertran1000"

// mDNS name of the light controller (XMasLights_v2's HOSTNAME), without ".local".
#define LIGHTS_HOSTNAME "xmaslights"

// Password for uploading new remote firmware over WiFi (Arduino IDE asks for it). "" disables it.
#define OTA_PASSWORD  "xmaslights"
