/*
 Copyright (C) 2025 uliuc <uliuc@gmx.net>
 Copyright (C) 2026 retroelec <retroelec42@gmail.com> (modifications)

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/
#include "Config.h"

#ifdef USE_WIFI
#include "WiFiManager.h"

#include "ExtCmdQueue.h"
#include "platform/PlatformManager.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <esp_coexist.h>
#include <set>
#include <vector>

static const char *TAG = "WIFI";

// offset and length of the ip address field in the OSD box (an IPv4 address
// has at most 15 characters)
static const size_t IPADDR_OFFSET = 40;
static const size_t IPADDR_MAXLEN = 15;

// the C64 sees 64 KB of RAM
static const size_t C64_RAM_SIZE = 1 << 16;

// returns the value of a hex character, -1 if it is not a hex character
static int hexValue(char c) {
  if ((c >= '0') && (c <= '9')) {
    return c - '0';
  }
  if ((c >= 'a') && (c <= 'f')) {
    return c - 'a' + 10;
  }
  if ((c >= 'A') && (c <= 'F')) {
    return c - 'A' + 10;
  }
  return -1;
}

// escapes the characters that would break the html attribute/text
static String escapeHtml(const String &text) {
  String escaped;
  escaped.reserve(text.length());
  for (const char c : text) {
    switch (c) {
    case '&':
      escaped += F("&amp;");
      break;
    case '<':
      escaped += F("&lt;");
      break;
    case '>':
      escaped += F("&gt;");
      break;
    case '\'':
      escaped += F("&#39;");
      break;
    case '"':
      escaped += F("&quot;");
      break;
    default:
      escaped += c;
      break;
    }
  }
  return escaped;
}

WiFiManager::WiFiManager()
    : server(nullptr), connecting(false), restartAtMs(0) {}

WiFiManager::~WiFiManager() {
  if (server) {
    delete server;
  }
}

void WiFiManager::init(std::function<void()> onConnected) {
  if (onConnected) {
    addConnectedCallback(onConnected);
  }

  if (initialized) {
    // If already initialized and connected, execute callbacks immediately
    if (isConnected()) {
      executeConnectedCallbacks();
    }
    return;
  }

  initialized = true;

  // Prefer WiFi over BLE for radio coexistence stability
  esp_coex_preference_set(ESP_COEX_PREFER_WIFI);

  PlatformManager::getInstance().log(LOG_INFO, TAG, "Init Wifi");

  // create webserver instance
  server = new AsyncWebServer(WIFI_MANAGER_WEB_PORT);

  // C64 program upload endpoint
  server->on(
      "/upload_c64_program", HTTP_POST, [this](AsyncWebServerRequest *request) {
        PlatformManager::getInstance().log(
            LOG_INFO, TAG, "C64 program upload request received");

        if (!request->hasParam("start", true) ||
            !request->hasParam("data", true)) {
          request->send(400, "text/plain",
                        "ERROR: Missing 'start' or 'data' parameter");
          return;
        }
        const String startParam = request->getParam("start", true)->value();
        const String dataParam = request->getParam("data", true)->value();

        // start address: 16 bit hex, must be inside the C64 RAM
        char *parseEnd = nullptr;
        const unsigned long start = strtoul(startParam.c_str(), &parseEnd, 16);
        if ((parseEnd == startParam.c_str()) || (*parseEnd != '\0') ||
            (start >= C64_RAM_SIZE)) {
          request->send(400, "text/plain", "ERROR: Invalid 'start' parameter");
          return;
        }

        // data is a hex string: 2 characters per byte
        if (((dataParam.length() % 2) != 0) || (dataParam.length() == 0)) {
          request->send(400, "text/plain", "ERROR: Invalid 'data' parameter");
          return;
        }
        const size_t numBytes = dataParam.length() / 2;
        // never write past the end of the C64 RAM
        if ((start + numBytes) > C64_RAM_SIZE) {
          request->send(400, "text/plain",
                        "ERROR: Program does not fit into RAM");
          return;
        }
        if (ram == nullptr) {
          request->send(400, "text/plain",
                        "ERROR: RAM pointer not initialized");
          return;
        }

        std::vector<uint8_t> binaryData;
        binaryData.reserve(numBytes);
        for (size_t i = 0; i < dataParam.length(); i += 2) {
          const int hi = hexValue(dataParam[i]);
          const int lo = hexValue(dataParam[i + 1]);
          if ((hi < 0) || (lo < 0)) {
            request->send(400, "text/plain", "ERROR: Invalid 'data' parameter");
            return;
          }
          binaryData.push_back(static_cast<uint8_t>((hi << 4) | lo));
        }

        PlatformManager::getInstance().log(
            LOG_INFO, TAG, "Writing %u bytes to RAM at 0x%04x",
            static_cast<unsigned>(binaryData.size()),
            static_cast<unsigned>(start));
        for (size_t i = 0; i < binaryData.size(); i++) {
          ram[start + i] = binaryData[i];
        }
        request->send(200, "text/plain", "OK: Program loaded to RAM");
        PlatformManager::getInstance().log(
            LOG_INFO, TAG, "C64 program loaded to RAM: %u bytes at 0x%04x",
            static_cast<unsigned>(binaryData.size()),
            static_cast<unsigned>(start));
      });

  // event callback to start services when WiFi is ready
  WiFi.onEvent([this](WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "Wifi connected. IP address: %s",
                                         WiFi.localIP().toString().c_str());
      startServices();
    }
  });

  String storedSSID;
  String storedPASS;
  if (prefs.begin("wifi", true)) {
    storedSSID = prefs.getString("ssid", "");
    storedPASS = prefs.getString("pass", "");
    prefs.end();
  } else {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "cannot read the WiFi credentials");
  }

  if (storedSSID.length()) {
    connectToWiFi(storedSSID, storedPASS);
  } else {
    startCaptivePortal();
  }
}

void WiFiManager::handle() {
  const uint32_t now = millis();

  if (connecting.load(std::memory_order_acquire)) {
    if (WiFi.status() == WL_CONNECTED) {
      // connected, but the GOT_IP event has not been handled (should not
      // happen): run the same work as the event callback
      PlatformManager::getInstance().log(
          LOG_WARN, TAG, "missed GOT_IP event, starting services");
      startServices();
    } else if ((now - connectStartMs) >= WIFI_MANAGER_CONNECT_TIMEOUT_MS) {
      // the stored credentials did not work: let the user configure WiFi again
      connecting.store(false, std::memory_order_release);
      PlatformManager::getInstance().log(
          LOG_WARN, TAG,
          "connection attempt timed out, starting captive portal");
      WiFi.disconnect(true);
      startCaptivePortal();
    }
  }

  // the captive portal asked for a reboot; done here (and not inside the
  // request handler) so the HTTP answer of the handler is sent before
  const uint32_t restartAt = restartAtMs.load(std::memory_order_acquire);
  if ((restartAt != 0) && (static_cast<int32_t>(now - restartAt) >= 0)) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "rebooting...");
    ESP.restart();
  }
}

bool WiFiManager::isConnected() const { return WiFi.status() == WL_CONNECTED; }

String WiFiManager::getIPAddress() const { return WiFi.localIP().toString(); }

AsyncWebServer *WiFiManager::getServer() const { return server; }

String WiFiManager::getNetworksHTML() {
  // a short scan time per channel keeps the blocking time low (the result is
  // only used for the dropdown of the captive portal)
  const int n = WiFi.scanNetworks(false, false, false, 120);
  String options;
  std::set<String> seenSSIDs;

  for (int i = 0; i < n; i++) {
    const String ssid = WiFi.SSID(i);

    if ((ssid.length() == 0) || (seenSSIDs.count(ssid) != 0)) {
      continue;
    }
    seenSSIDs.insert(ssid);
    options += "<option value='" + escapeHtml(ssid) + "'>" + escapeHtml(ssid) +
               "</option>";
  }
  WiFi.scanDelete();

  if (options.length() == 0) {
    PlatformManager::getInstance().log(LOG_WARN, TAG, "no WiFi networks found");
  }
  return options;
}

void WiFiManager::startCaptivePortal() {
  // scanning is only supported in station (or AP+station) mode, so the
  // networks are collected before the access point is started. This blocks the
  // caller for a few seconds, feed the watchdog to be on the safe side.
  WiFi.mode(WIFI_STA);
  PlatformManager::getInstance().feedWDT();
  const String networks = getNetworksHTML();
  PlatformManager::getInstance().feedWDT();

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(WIFI_MANAGER_AP_SSID, WIFI_MANAGER_AP_PASSWORD)) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "cannot start the access point");
  }

  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "Wifi access point ip address: %s",
                                     WiFi.softAPIP().toString().c_str());

  if (!dnsServer.start(53, "*", WiFi.softAPIP())) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "cannot start the dns server");
  }

  server->on("/", HTTP_GET, [networks](AsyncWebServerRequest *request) {
    String page = WIFI_MANAGER_PORTAL_HTML;
    page.replace("%NETWORKS%", networks);
    request->send(200, "text/html", page);
  });

  // Android / iOS captive portal triggers
  server->on("/generate_204", HTTP_GET,
             [](AsyncWebServerRequest *r) { r->redirect("/"); });
  server->on("/hotspot-detect.html", HTTP_GET,
             [](AsyncWebServerRequest *r) { r->redirect("/"); });
  server->on("/connecttest.txt", HTTP_GET,
             [](AsyncWebServerRequest *r) { r->redirect("/"); });

  server->on("/save", HTTP_POST, [this](AsyncWebServerRequest *request) {
    if (!request->hasParam("ssid", true) ||
        !request->hasParam("password", true)) {
      request->send(400, "text/plain", "ERROR: Missing ssid or password");
      return;
    }
    const String newSSID = request->getParam("ssid", true)->value();
    const String newPass = request->getParam("password", true)->value();
    if (newSSID.length() == 0) {
      request->send(400, "text/plain", "ERROR: Empty ssid");
      return;
    }

    if (!prefs.begin("wifi", false)) {
      request->send(500, "text/plain", "ERROR: Cannot store the credentials");
      return;
    }
    prefs.putString("ssid", newSSID);
    prefs.putString("pass", newPass);
    prefs.end();
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "stored credentials for ssid %s", newSSID.c_str());

    // the answer is sent by the async server after this handler returned, so
    // the reboot is done later from handle()
    request->send(200, "text/html", "<h3>REBOOTING AND CONNECTING...</h3>");
    restartAtMs.store(millis() + WIFI_MANAGER_RESTART_DELAY_MS,
                      std::memory_order_release);
  });

  // Start web server for captive portal
  if (server) {
    server->begin();
    serverStarted = true;
  }
}

void WiFiManager::connectToWiFi(const String &ssid, const String &pass) {
  PlatformManager::getInstance().log(
      LOG_INFO, TAG, "Trying to connect to ssid %s", ssid.c_str());

  WiFi.mode(WIFI_STA);
  // no modem sleep: lower latency for the web socket and better coexistence
  // with BLE (the cost is a higher power consumption)
  WiFi.setSleep(false);
  // the connection is established asynchronously, see the GOT_IP event and
  // the timeout in handle()
  WiFi.begin(ssid.c_str(), pass.c_str());
  connectStartMs = millis();
  connecting.store(true, std::memory_order_release);
}

void WiFiManager::startServices() {
  connecting.store(false, std::memory_order_release);

  // Start web server for OTA and upload functionality
  // Only start if not already started (e.g., by captive portal)
  if (server && !serverStarted) {
    server->begin();
    serverStarted = true;
  }

  executeConnectedCallbacks();
}

void WiFiManager::executeConnectedCallbacks() {
  // copy the list: a callback may register another callback
  std::vector<std::function<void()>> callbacks;
  {
    std::lock_guard<std::mutex> lock(callbacksMutex);
    callbacks = connectedCallbacks;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "Executing %d connected callbacks",
                                     static_cast<int>(callbacks.size()));
  for (auto &callback : callbacks) {
    if (callback) {
      callback();
    }
  }
}

void WiFiManager::addConnectedCallback(std::function<void()> callback) {
  if (!callback) {
    return;
  }
  std::lock_guard<std::mutex> lock(callbacksMutex);
  connectedCallbacks.push_back(callback);
}

void WiFiManager::displayIPAddress() {
  static const uint8_t ipaddrbox[] =
      "\x55\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
      "\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x49"
      "\x42\x15\x13\x05\x20\x08\x14\x14\x10\x3a\x2f\x2f               \x42"
      "\x4a\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
      "\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x4b";
  const std::string ip = std::string(getInstance()->getIPAddress().c_str());

  ExtCmdQueue::ExternalCmd extcmd{};
  extcmd.param[2] = 6;
  extcmd.param[3] = 5;
  extcmd.param[4] = 28;
  extcmd.param[5] = 3;
  extcmd.param[6] = 1;
  extcmd.param[7] = 0;
  extcmd.param[8] = 10;
  extcmd.param[9] = 0;
  extcmd.param[10] = 1;

  // the box is built in a local buffer, so the method stays reentrant and the
  // ip address cannot write past the reserved field
  uint8_t box[sizeof(ipaddrbox)];
  memcpy(box, ipaddrbox, sizeof(ipaddrbox));
  memcpy(&box[IPADDR_OFFSET], ip.c_str(), std::min(ip.length(), IPADDR_MAXLEN));
  memcpy(&extcmd.param[11], box, 28 * 3);

  extcmd.cmd = ExtCmd::WRITEOSD;
  if (!ExtCmdQueue::getInstance().push(extcmd)) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "cannot show the ip address");
  }
}

#endif // USE_WIFI
