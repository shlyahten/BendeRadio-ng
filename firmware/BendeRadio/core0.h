#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <Audio.h>

#include "config.h"

#include <EEManager.h>

struct Data {
    bool state = 0;
    int8_t vol = 10;
    int8_t bright_eyes = 5;
    int8_t bright_mouth = 2;
    uint16_t trsh = 50;
    uint8_t mode = 0;
    char wifi_ssid[32] = "";
    char wifi_pass[64] = "";
    char custom_station[128] = "";
    uint8_t wifi_configured = 0;
};

#define MAX_STATIONS 10
#define MAX_URL_LEN 128

struct StationData {
    char urls[MAX_STATIONS][MAX_URL_LEN];
    uint8_t count = 0;
    uint8_t current = 0;
    uint8_t initialized = 0;
};

extern Audio audio;
extern const char* reconnect;
extern bool wifi_fallback;
extern StationData stationData;
extern EEManager stationMemory;

void change_state();
void anim_search();
void handle_root();
void handle_scan();
void save_config();
void handle_stations_get();
void handle_station_add();
void handle_station_delete();
void handle_station_move();
void handle_station_update();
void handle_station_select();
void handle_stations_page();
void start_web_server(bool ap_mode);
void start_ap_mode();
void core0(void *p);