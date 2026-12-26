/*
 Copyright (C) 2024-2026 retroelec <retroelec42@gmail.com>
 (original code extensions)

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
 Public License for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/
#include "RestAPI.h"

#ifdef PLATFORM_LINUX

#include "C64Sys.h"
#include "Config.h"
#include "ExtCmd.h"
#include "ExtCmdQueue.h"
#include "VIC.h"
#include "debug/Debugger.h"
#include "display/DisplayDriver.h"
#include "nlohmann/json.hpp"
#include "platform/PlatformManager.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

// Config.h defines USE_DEBUGGER for every PLATFORM_LINUX build (Linux and
// macOS), so this file can rely on the debugger being compiled in: the
// register snapshot, the memory access and the trace all go through it. The
// flag exists to keep the ESP32 builds free of the debug hooks, not to gate
// the REST API.
#ifndef USE_DEBUGGER
#error "the REST API requires USE_DEBUGGER, see Config.h"
#endif

static const char *TAG = "RestAPI";

// The 16 colours the displays use are defined once in DisplayDriver as
// RGB565. The PPM export takes them from there, so it cannot show a different
// palette than the emulator itself. The members are protected, hence the
// small accessor.
namespace {
struct DisplayPalette : DisplayDriver {
  static const uint16_t *colors() { return c64Colors; }
};
} // namespace

/// Returns the value of a query parameter, empty string if not present.
static std::string queryValue(const std::string &query,
                              const std::string &key) {
  size_t pos = 0;
  while (pos <= query.size()) {
    size_t amp = query.find('&', pos);
    if (amp == std::string::npos) {
      amp = query.size();
    }
    std::string pair = query.substr(pos, amp - pos);
    size_t eq = pair.find('=');
    if (eq != std::string::npos) {
      if (pair.substr(0, eq) == key) {
        return pair.substr(eq + 1);
      }
    }
    if (amp == query.size()) {
      break;
    }
    pos = amp + 1;
  }
  return "";
}

/// Parses an unsigned number (decimal or 0x...), returns false on garbage.
static bool parseNumber(const std::string &text, unsigned long &value) {
  if (text.empty()) {
    return false;
  }
  char *end = nullptr;
  errno = 0;
  unsigned long v = std::strtoul(text.c_str(), &end, 0);
  if ((errno != 0) || (end == text.c_str()) || (*end != '\0')) {
    return false;
  }
  value = v;
  return true;
}

static std::string hexDump(const std::string &data, uint32_t baseAddr) {
  std::string out;
  char line[80];
  for (size_t i = 0; i < data.size(); i += 16) {
    uint32_t addr = baseAddr + static_cast<uint32_t>(i);
    std::string hex;
    std::string ascii;
    for (size_t j = 0; j < 16; j++) {
      if (i + j < data.size()) {
        uint8_t b = static_cast<uint8_t>(data[i + j]);
        snprintf(line, sizeof(line), "%02x ", b);
        hex += line;
        ascii += ((b >= 0x20) && (b < 0x7f)) ? static_cast<char>(b) : '.';
      } else {
        hex += "   ";
      }
      if (j == 7) {
        hex += ' ';
      }
    }
    snprintf(line, sizeof(line), "%04x: %s |%s|\n", addr, hex.c_str(),
             ascii.c_str());
    out += line;
  }
  return out;
}

RestAPI::RestAPI(C64Sys *cpu, int port)
    : cpu(cpu), port(port), serverFd(-1), running(false) {}

RestAPI::~RestAPI() { stop(); }

void RestAPI::start() {
  if (running.load(std::memory_order_acquire)) {
    PlatformManager::getInstance().log(LOG_INFO, TAG,
                                       "already running on port %d", port);
    return;
  }

  running.store(true, std::memory_order_release);
  serverThread = std::thread(&RestAPI::serverLoop, this);
  serverThread.detach();
  PlatformManager::getInstance().log(
      LOG_INFO, TAG, "started on port %d (localhost only)", port);
}

void RestAPI::stop() {
  running.store(false, std::memory_order_release);
  if (serverFd >= 0) {
    ::shutdown(serverFd, SHUT_RDWR);
    ::close(serverFd);
    serverFd = -1;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG, "stopped");
}

void RestAPI::serverLoop() {
  serverFd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (serverFd < 0) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "failed to create socket");
    running.store(false, std::memory_order_release);
    return;
  }

  int opt = 1;
  if (::setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "failed to set SO_REUSEADDR");
  }

  struct sockaddr_in address;
  std::memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // localhost only
  address.sin_port = htons(port);

  if (::bind(serverFd, (struct sockaddr *)&address, sizeof(address)) < 0) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "failed to bind to port %d", port);
    ::close(serverFd);
    serverFd = -1;
    running.store(false, std::memory_order_release);
    return;
  }

  if (::listen(serverFd, 5) < 0) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "failed to listen on socket");
    ::close(serverFd);
    serverFd = -1;
    running.store(false, std::memory_order_release);
    return;
  }

  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "listening on http://localhost:%d", port);

  struct sockaddr_in clientAddr;
  socklen_t clientAddrLen = sizeof(clientAddr);

  while (running.load(std::memory_order_acquire)) {
    int clientFd =
        ::accept(serverFd, (struct sockaddr *)&clientAddr, &clientAddrLen);
    if (clientFd < 0) {
      if (running.load(std::memory_order_acquire)) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG, "accept() failed");
      }
      break;
    }
    handleClient(clientFd);
    ::close(clientFd);
  }

  ::close(serverFd);
  serverFd = -1;
  PlatformManager::getInstance().log(LOG_INFO, TAG, "server loop ended");
}

void RestAPI::handleClient(int clientFd) {
  // Read request (HTTP headers + body). The body may span several reads
  // (snapshot uploads are ~131 KB), so the completeness check has to run on
  // every iteration, not only when the end of the headers is detected.
  std::string request;
  char buf[4096];
  bool headerEndFound = false;
  size_t bodyStart = 0;
  size_t contentLength = 0;

  while (true) {
    ssize_t n = ::read(clientFd, buf, sizeof(buf) - 1);
    if (n <= 0) {
      break;
    }
    request.append(buf, n);

    if (!headerEndFound) {
      size_t headerEnd = request.find("\r\n\r\n");
      if (headerEnd == std::string::npos) {
        if (request.size() > MAX_HEADER_BYTES) {
          sendResponse(clientFd, 431, "Request Header Fields Too Large");
          return;
        }
        continue;
      }
      headerEndFound = true;
      bodyStart = headerEnd + 4;
      // Parse Content-Length from headers
      size_t clPos = request.find("Content-Length: ");
      if (clPos != std::string::npos) {
        clPos += 16; // length of "Content-Length: "
        size_t clEnd = request.find("\r\n", clPos);
        if (clEnd == std::string::npos) {
          clEnd = request.size();
        }
        contentLength = std::strtoul(
            request.substr(clPos, clEnd - clPos).c_str(), nullptr, 10);
      }
      if (contentLength > MAX_BODY_BYTES) {
        sendResponse(clientFd, 413, "Payload Too Large");
        return;
      }
    }
    if (request.size() - bodyStart >= contentLength) {
      break;
    }
  }

  // Parse and route the request
  std::string method, path, body;
  if (parseRequest(request, method, path, body)) {
    routeRequest(method, path, body, clientFd);
  } else {
    sendResponse(clientFd, 400, "Bad Request");
  }
}

bool RestAPI::parseRequest(const std::string &request, std::string &method,
                           std::string &path, std::string &body) {
  // Parse request line: "POST /api/load HTTP/1.1"
  size_t firstSpace = request.find(' ');
  if (firstSpace == std::string::npos) {
    return false;
  }
  method = request.substr(0, firstSpace);

  size_t secondSpace = request.find(' ', firstSpace + 1);
  if (secondSpace == std::string::npos) {
    return false;
  }
  path = request.substr(firstSpace + 1, secondSpace - firstSpace - 1);

  // Extract body after headers
  size_t headerEnd = request.find("\r\n\r\n");
  if (headerEnd != std::string::npos) {
    body = request.substr(headerEnd + 4);
  }

  return true;
}

void RestAPI::sendResponse(int clientFd, int statusCode,
                           const std::string &statusText,
                           const std::string &contentType,
                           const std::string &body,
                           const std::string &extraHeaders) {
  std::string response =
      "HTTP/1.1 " + std::to_string(statusCode) + " " + statusText +
      "\r\n"
      "Access-Control-Allow-Origin: *\r\n"
      "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, "
      "OPTIONS\r\n"
      "Access-Control-Allow-Headers: Content-Type\r\n";
  response += extraHeaders;
  response += "Connection: close\r\n";

  if (!body.empty()) {
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  } else {
    response += "Content-Length: 0\r\n";
  }

  response += "\r\n";
  if (!body.empty()) {
    response += body;
  }

  // A single write() may transfer less than requested (screenshots and
  // snapshot downloads are far bigger than a socket buffer), so loop.
  size_t sent = 0;
  while (sent < response.size()) {
    ssize_t n =
        ::write(clientFd, response.data() + sent, response.size() - sent);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if (n == 0) {
      break;
    }
    sent += static_cast<size_t>(n);
  }
}

void RestAPI::routeRequest(const std::string &method, const std::string &path,
                           const std::string &body, int clientFd) {
  std::string reqPath = path;
  std::string query;
  size_t qpos = path.find('?');
  if (qpos != std::string::npos) {
    reqPath = path.substr(0, qpos);
    query = path.substr(qpos + 1);
  }

  // Handle CORS preflight
  if (method == "OPTIONS") {
    sendResponse(clientFd, 204, "No Content");
    return;
  }

  // ----- debugger helpers -----
  // Forwards a request to the emulator thread and answers with its result.
  auto debugCall = [&](const std::string &op, const std::string &args,
                       int clientFd) {
    Debugger::Reply reply = cpu->dbg.call(op, args);
    if (reply.ok) {
      sendResponse(clientFd, 200, "OK", "application/json", reply.json);
      return;
    }
    nlohmann::json err;
    err["error"] = reply.error;
    bool timeout = reply.error.find("timeout") != std::string::npos;
    sendResponse(clientFd, timeout ? 504 : 400,
                 timeout ? "Gateway Timeout" : "Bad Request",
                 "application/json", err.dump());
  };

  // Same, but with arguments built from the request body.
  auto debugCallBody = [&](const std::string &op, int clientFd) {
    debugCall(op, body.empty() ? "{}" : body, clientFd);
  };

  // ----- POST endpoints (commands) -----
  if (method == "POST") {
    std::string filename;
    ExtCmdQueue::ExternalCmd extcmd;
    std::memset(&extcmd, 0, sizeof(extcmd));

    if (reqPath == "/api/memory") {
      debugCallBody("mem.write", clientFd);
      return;
    }
    if (reqPath == "/api/debug/step") {
      debugCallBody("debug.step", clientFd);
      return;
    }
    if (reqPath == "/api/debug/run") {
      debugCall("debug.run", "{}", clientFd);
      return;
    }
    if (reqPath == "/api/debug/halt") {
      debugCall("debug.halt", "{}", clientFd);
      return;
    }
    if (reqPath == "/api/debug/runto") {
      debugCallBody("debug.runto", clientFd);
      return;
    }
    if (reqPath == "/api/debug/frames") {
      debugCallBody("debug.frames", clientFd);
      return;
    }
    if (reqPath == "/api/debug/registers") {
      debugCallBody("registers.set", clientFd);
      return;
    }
    if (reqPath == "/api/osd") {
      debugCallBody("osd.set", clientFd);
      return;
    }
    if (reqPath == "/api/debug/break") {
      debugCallBody("bp.add", clientFd);
      return;
    }

    if (reqPath == "/api/load") {
      try {
        auto json = nlohmann::json::parse(body);
        filename = json["filename"].get<std::string>();
      } catch (...) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                           "invalid JSON body for /api/load");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      // Remove .prg extension if present (AUTOSTART adds it)
      if (filename.size() > 4 &&
          filename.substr(filename.size() - 4) == ".prg") {
        filename = filename.substr(0, filename.size() - 4);
      }
      extcmd.cmd = ExtCmd::AUTOSTART;
      std::copy(filename.begin(), filename.end(), &extcmd.param[2]);
      extcmd.param[2 + filename.size()] = '\0';
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "/api/load: queued AUTOSTART '%s'", filename.c_str());

    } else if (reqPath == "/api/reset") {
      extcmd.cmd = ExtCmd::RESET;
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "/api/reset: queued RESET");

    } else if (reqPath == "/api/pause") {
      extcmd.cmd = ExtCmd::PAUSE;
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "/api/pause: queued PAUSE");

    } else if (reqPath == "/api/d64") {
      // Attaches a disk image from the programs directory, the same way the
      // file dialog in the SDL window does.
      try {
        auto json = nlohmann::json::parse(body);
        filename = json["filename"].get<std::string>();
      } catch (...) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                           "invalid JSON body for /api/d64");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (filename.size() > 4 &&
          filename.substr(filename.size() - 4) == ".d64") {
        filename = filename.substr(0, filename.size() - 4);
      }
      if (filename.size() >= sizeof(extcmd.param) - 2) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      extcmd.cmd = ExtCmd::ATTACHD64;
      std::copy(filename.begin(), filename.end(), &extcmd.param[2]);
      extcmd.param[2 + filename.size()] = '\0';
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "/api/d64: queued ATTACHD64 '%s'", filename.c_str());

    } else if (reqPath == "/api/key") {
      try {
        auto json = nlohmann::json::parse(body);
        extcmd.param[0] = json["dc00"].get<int>();
        extcmd.param[1] = json["dc01"].get<int>();
        extcmd.param[2] = json.value("shift", 0);
        extcmd.param[3] = json.value("duration", 3);
      } catch (...) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                           "invalid JSON body for /api/key");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      extcmd.cmd = ExtCmd::SENDKEY;
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "/api/key: queued SENDKEY dc00=%x dc01=%x",
          extcmd.param[0], extcmd.param[1]);

    } else if (reqPath == "/api/joy") {
      try {
        auto json = nlohmann::json::parse(body);
        extcmd.param[0] = json["value"].get<int>();
      } catch (...) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                           "invalid JSON body for /api/joy");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      extcmd.cmd = ExtCmd::SENDJOY;
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }

    } else if (reqPath == "/api/kbjoystick") {
      // POST /api/kbjoystick – set keyboard joystick mode
      try {
        auto json = nlohmann::json::parse(body);
        int mode = json["mode"].get<int>();
        if (mode == 1) {
          extcmd.cmd = ExtCmd::KBJOYSTICKMODE1;
        } else if (mode == 2) {
          extcmd.cmd = ExtCmd::KBJOYSTICKMODE2;
        } else {
          extcmd.cmd = ExtCmd::KBJOYSTICKMODEOFF;
        }
      } catch (...) {
        PlatformManager::getInstance().log(
            LOG_ERROR, TAG, "invalid JSON body for /api/kbjoystick");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "/api/kbjoystick: queued mode");

    } else if (reqPath == "/api/volume") {
      // POST /api/volume – set the sound volume (0..255), 0 mutes the output
      int value = -1;
      try {
        auto json = nlohmann::json::parse(body);
        value = json["value"].get<int>();
      } catch (...) {
        PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                           "invalid JSON body for /api/volume");
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if ((value < 0) || (value > 255)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      extcmd.cmd = ExtCmd::SETVOLUME;
      extcmd.param[0] = static_cast<uint8_t>(value);
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      // The command runs in the emulator thread, so report the value that was
      // accepted instead of reading the SID back.
      std::string jsonStr =
          std::string("{\"ok\":true,\"volume\":") + std::to_string(value) + "}";
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "/api/volume: queued SETVOLUME %d", value);
      sendResponse(clientFd, 200, "OK", "application/json", jsonStr);
      return;

    } else if (reqPath == "/api/shutdown") {
      // The emulator's one second timer calls board->powerOff(), which is
      // exit(0) on Linux, so the answer has to leave before that.
      cpu->poweroff.store(true, std::memory_order_release);
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "/api/shutdown: shutting down");
      sendResponse(clientFd, 200, "OK", "application/json", "{\"ok\":true}");
      return;

    } else {
      PlatformManager::getInstance().log(LOG_INFO, TAG, "unknown POST path: %s",
                                         reqPath.c_str());
      sendResponse(clientFd, 404, "Not Found");
      return;
    }

    // The command only reached the queue here, it has not run yet. 202 tells
    // a client to poll the state instead of assuming the work is done.
    sendResponse(clientFd, 202, "Accepted");

    // ----- PUT endpoints (data upload) -----
  } else if (method == "PUT") {
    if (reqPath == "/api/snapshot") {
      debugCall("snapshot.load", body, clientFd);
      return;
    }
    sendResponse(clientFd, 404, "Not Found");

    // ----- DELETE endpoints -----
  } else if (method == "DELETE") {
    if (reqPath == "/api/d64") {
      ExtCmdQueue::ExternalCmd extcmd;
      std::memset(&extcmd, 0, sizeof(extcmd));
      extcmd.cmd = ExtCmd::DETACHD64;
      if (!ExtCmdQueue::getInstance().push(extcmd)) {
        sendResponse(clientFd, 503, "Service Unavailable");
        return;
      }
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "/api/d64: queued DETACHD64");
      sendResponse(clientFd, 202, "Accepted");
      return;
    }
    if (reqPath == "/api/trace") {
      debugCall("trace.clear", "{}", clientFd);
      return;
    }
    if (reqPath == "/api/debug/break") {
      debugCall("bp.clear", "{}", clientFd);
      return;
    }
    if (reqPath.rfind("/api/debug/break/", 0) == 0) {
      std::string idText = reqPath.substr(17);
      unsigned long id = 0;
      if (!parseNumber(idText, id)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      nlohmann::json args;
      args["id"] = static_cast<int>(id);
      debugCall("bp.del", args.dump(), clientFd);
      return;
    }
    sendResponse(clientFd, 404, "Not Found");

    // ----- GET endpoints (data queries) -----
  } else if (method == "GET") {
    if (reqPath == "/api/cpu") {
      debugCall("state", "{}", clientFd);
      return;
    }

    if (reqPath == "/api/snapshot") {
      Debugger::Reply reply = cpu->dbg.call("snapshot.save", "{}");
      if (!reply.ok) {
        nlohmann::json err;
        err["error"] = reply.error;
        bool timeout = reply.error.find("timeout") != std::string::npos;
        sendResponse(clientFd, timeout ? 504 : 400,
                     timeout ? "Gateway Timeout" : "Bad Request",
                     "application/json", err.dump());
        return;
      }
      sendResponse(clientFd, 200, "OK", "application/octet-stream", reply.data,
                   "Content-Disposition: attachment; "
                   "filename=\"c64snapshot.bin\"\r\n");
      return;
    }

    if (reqPath == "/api/disasm") {
      unsigned long addr = 0;
      unsigned long count = 10;
      std::string addrText = queryValue(query, "addr");
      std::string countText = queryValue(query, "count");
      if (!addrText.empty() && !parseNumber(addrText, addr)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (!countText.empty() && !parseNumber(countText, count)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      nlohmann::json args;
      args["addr"] = addr & 0xffff;
      args["count"] = count;
      debugCall("disasm", args.dump(), clientFd);
      return;
    }

    if (reqPath == "/api/trace") {
      unsigned long count = 64;
      std::string countText = queryValue(query, "count");
      if (!countText.empty() && !parseNumber(countText, count)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      nlohmann::json args;
      args["count"] = count;
      debugCall("trace.read", args.dump(), clientFd);
      return;
    }

    if (reqPath == "/api/debug/break") {
      debugCall("bp.list", "{}", clientFd);
      return;
    }

    if (reqPath == "/api/screen/text") {
      // The grid is read by the emulator thread at an instruction boundary,
      // so it comes from one consistent moment and honours the VIC bank.
      debugCall("screen.text", "{}", clientFd);
      return;

    } else if (reqPath == "/api/screen/ppm") {
      Debugger::Reply reply = cpu->dbg.call("screen.bitmap", "{}");
      if (!reply.ok || reply.data.size() != 320 * 200) {
        nlohmann::json err;
        err["error"] = reply.ok ? "unexpected bitmap size" : reply.error;
        sendResponse(clientFd, 502, "Bad Gateway", "application/json",
                     err.dump());
        return;
      }

      // Build PPM image (P6 binary format) from the copy taken above.
      std::string ppm;
      ppm.reserve(15 + 320 * 200 * 3); // header + RGB data
      ppm += "P6\n320 200\n255\n";
      const uint16_t *colors = DisplayPalette::colors();
      for (int i = 0; i < 320 * 200; i++) {
        uint8_t ci = static_cast<uint8_t>(reply.data[i]) & 0x0f;
        uint16_t rgb565 = colors[ci];
        // same conversion to 8 bit channels that the displays use
        ppm.push_back(static_cast<char>(((rgb565 >> 11) & 0x1f) * 255 / 31));
        ppm.push_back(static_cast<char>(((rgb565 >> 5) & 0x3f) * 255 / 63));
        ppm.push_back(static_cast<char>((rgb565 & 0x1f) * 255 / 31));
      }

      sendResponse(clientFd, 200, "OK", "image/x-portable-pixmap", ppm);

    } else if (reqPath == "/api/status") {
      // A machine is stopped if either the pause command or the debugger
      // halted it. Everything else lives in /api/cpu.
      bool paused = cpu->cpuhalted;
      nlohmann::json j;
      // Tells a client which process it is talking to, which matters as soon
      // as more than one instance is running.
      j["pid"] = static_cast<int>(::getpid());
      j["halted"] = paused || cpu->dbg.isHalted();
      j["haltReason"] = paused ? "pause" : cpu->dbg.haltReasonName();
      j["cycles"] = cpu->getCyclesTotal();
      j["rasterline"] = cpu->vic.rasterline;
      j["joystickMode"] = cpu->joystickmode;
      j["kbJoystickMode"] = cpu->kbjoystickmode;

      std::string jsonStr = j.dump();
      sendResponse(clientFd, 200, "OK", "application/json", jsonStr);

    } else if (reqPath == "/api/volume") {
      // GET /api/volume – the volume the emulator mixes with (0..255)
      nlohmann::json j;
      j["volume"] = cpu->sid.getEmuVolume();
      std::string jsonStr = j.dump();
      sendResponse(clientFd, 200, "OK", "application/json", jsonStr);

    } else if (reqPath == "/api/memory") {
      // GET /api/memory?addr=0x1000&len=32[&raw=1][&format=json|hex|bin]
      unsigned long addr = 0;
      unsigned long len = 16;
      std::string addrText = queryValue(query, "addr");
      std::string lenText = queryValue(query, "len");
      std::string rawText = queryValue(query, "raw");
      std::string format = queryValue(query, "format");
      if (format.empty()) {
        format = "json";
      }
      if (!addrText.empty() && !parseNumber(addrText, addr)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (!lenText.empty() && !parseNumber(lenText, len)) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (addr > 0xffff) {
        sendResponse(clientFd, 400, "Bad Request");
        return;
      }
      if (len > 0x10000 - addr) {
        len = 0x10000 - addr;
      }
      bool raw = (rawText == "1") || (rawText == "true");

      nlohmann::json args;
      args["addr"] = addr;
      args["len"] = len;
      args["raw"] = raw;
      Debugger::Reply reply = cpu->dbg.call("mem.read", args.dump());
      if (!reply.ok) {
        nlohmann::json err;
        err["error"] = reply.error;
        bool timeout = reply.error.find("timeout") != std::string::npos;
        sendResponse(clientFd, timeout ? 504 : 400,
                     timeout ? "Gateway Timeout" : "Bad Request",
                     "application/json", err.dump());
        return;
      }
      if (format == "json") {
        sendResponse(clientFd, 200, "OK", "application/json", reply.json);
        return;
      }
      // Convert to a byte string for the text/binary output formats.
      nlohmann::json j = nlohmann::json::parse(reply.json);
      std::string bytes;
      bytes.reserve(len);
      for (const auto &v : j["data"]) {
        bytes.push_back(static_cast<char>(v.get<int>()));
      }
      if (format == "hex") {
        sendResponse(clientFd, 200, "OK", "text/plain",
                     hexDump(bytes, static_cast<uint32_t>(addr)));
      } else if (format == "bin") {
        sendResponse(clientFd, 200, "OK", "application/octet-stream", bytes);
      } else {
        sendResponse(clientFd, 400, "Bad Request");
      }

    } else {
      PlatformManager::getInstance().log(LOG_INFO, TAG, "unknown GET path: %s",
                                         reqPath.c_str());
      sendResponse(clientFd, 404, "Not Found");
    }

  } else {
    sendResponse(clientFd, 405, "Method Not Allowed");
  }
}
#endif // PLATFORM_LINUX
