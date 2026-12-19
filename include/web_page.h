// web_page.h — wireless firmware update page + OTA plumbing.
//
// Single self-hosted page (no external CSS/JS/font dependencies — the
// browser is connected to this device's own WiFi AP, which has no internet
// route). Pattern ported from ~/repos/Amidala's web/update.html and
// src/wifi_ap.cpp OTA handlers, trimmed down since Body Controller only
// needs this one page (Amidala's ~18-page setup uses a build-time embed
// script that isn't worth the overhead here).
#pragma once

#include <WiFi.h>
#include <WebServer.h>

extern WebServer webServer;
extern bool otaWebServerRunning;

// Route handlers only need registering once; the SoftAP and HTTP server are
// started/stopped on demand by CAPI WIFIAP,ON/OFF or BD:WIFI0/1.
void setupOTARoutes();

// Self-hosted AP (no external router dependency) + mDNS + web server. Starts
// off at boot to cut RF noise. Upgrades WIFI_STA to WIFI_AP_STA on
// WCB_MESH_CHANNEL when the mesh is running. Returns true if running.
bool startOTAWebServer();

// Stops only the SoftAP and HTTP server, leaving WIFI_STA (and the WCB mesh)
// running when active.
void stopOTAWebServer();
