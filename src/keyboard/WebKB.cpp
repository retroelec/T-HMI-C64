/*
 Copyright (C) 2025 uliuc <uliuc@gmx.net>
 Copyright (C) 2025-2026 retroelec <retroelec42@gmail.com> (modifications)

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

#include "../Config.h"
#ifdef USE_WEB_KEYBOARD
#include "WebKB.h"

#include "../ExtCmd.h"
#include "../ExtCmdQueue.h"

#include "../WiFiManager.h"
#include "../platform/PlatformManager.h"
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <cstring>

// html/css/javascript web keyboard
#include "htmlcode.h"

static const char *TAG = "WEBKB";

static const CodeTriple C64_KEYCODE_BREAK = {0x7f, 0x7f, 0x80};
static const CodeTriple C64_KEYCODE_RETURN = {0xfe, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_BACKSPACE = {0xfe, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_SPACE = {0x7f, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_0 = {0xef, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_1 = {0x7f, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_2 = {0x7f, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_3 = {0xfd, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_4 = {0xfd, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_5 = {0xfb, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_6 = {0xfb, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_7 = {0xf7, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_8 = {0xf7, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_9 = {0xef, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_0_CTRL = {0xef, 0xf7, 0x02};
static const CodeTriple C64_KEYCODE_1_CTRL = {0x7f, 0xfe, 0x02};
static const CodeTriple C64_KEYCODE_2_CTRL = {0x7f, 0xf7, 0x02};
static const CodeTriple C64_KEYCODE_3_CTRL = {0xfd, 0xfe, 0x02};
static const CodeTriple C64_KEYCODE_4_CTRL = {0xfd, 0xf7, 0x02};
static const CodeTriple C64_KEYCODE_5_CTRL = {0xfb, 0xfe, 0x02};
static const CodeTriple C64_KEYCODE_6_CTRL = {0xfb, 0xf7, 0x02};
static const CodeTriple C64_KEYCODE_7_CTRL = {0xf7, 0xfe, 0x02};
static const CodeTriple C64_KEYCODE_8_CTRL = {0xf7, 0xf7, 0x02};
static const CodeTriple C64_KEYCODE_9_CTRL = {0xef, 0xfe, 0x02};
static const CodeTriple C64_KEYCODE_1_COMMODORE = {0x7f, 0xfe, 0x04};
static const CodeTriple C64_KEYCODE_2_COMMODORE = {0x7f, 0xf7, 0x04};
static const CodeTriple C64_KEYCODE_3_COMMODORE = {0xfd, 0xfe, 0x04};
static const CodeTriple C64_KEYCODE_4_COMMODORE = {0xfd, 0xf7, 0x04};
static const CodeTriple C64_KEYCODE_5_COMMODORE = {0xfb, 0xfe, 0x04};
static const CodeTriple C64_KEYCODE_6_COMMODORE = {0xfb, 0xf7, 0x04};
static const CodeTriple C64_KEYCODE_7_COMMODORE = {0xf7, 0xfe, 0x04};
static const CodeTriple C64_KEYCODE_8_COMMODORE = {0xf7, 0xf7, 0x04};
static const CodeTriple C64_KEYCODE_W = {0xfd, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_A = {0xfd, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_Z = {0xfd, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_S = {0xfd, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_E = {0xfd, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_R = {0xfb, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_D = {0xfb, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_C = {0xfb, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_F = {0xfb, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_T = {0xfb, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_X = {0xfb, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_Y = {0xf7, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_G = {0xf7, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_B = {0xf7, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_H = {0xf7, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_U = {0xf7, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_V = {0xf7, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_I = {0xef, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_J = {0xef, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_M = {0xef, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_K = {0xef, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_O = {0xef, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_N = {0xef, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_P = {0xdf, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_L = {0xdf, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_MINUS = {0xdf, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_PERIOD = {0xdf, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_COMMA = {0xdf, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_Q = {0x7f, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_DOLLAR = {0xfd, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_LESS = {0xdf, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_RIGHT = {0xfe, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_LEFT = {0xfe, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_DOWN = {0xfe, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_UP = {0xfe, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_F1 = {0xfe, 0xef, 0x00};
static const CodeTriple C64_KEYCODE_F3 = {0xfe, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_F5 = {0xfe, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_F7 = {0xfe, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_F2 = {0xfe, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_F4 = {0xfe, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_F6 = {0xfe, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_F8 = {0xfe, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_W_SHIFT = {0xfd, 0xfd, 0x01};
static const CodeTriple C64_KEYCODE_A_SHIFT = {0xfd, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_Z_SHIFT = {0xfd, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_S_SHIFT = {0xfd, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_E_SHIFT = {0xfd, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_R_SHIFT = {0xfb, 0xfd, 0x01};
static const CodeTriple C64_KEYCODE_D_SHIFT = {0xfb, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_C_SHIFT = {0xfb, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_F_SHIFT = {0xfb, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_T_SHIFT = {0xfb, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_X_SHIFT = {0xfb, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_Y_SHIFT = {0xf7, 0xfd, 0x01};
static const CodeTriple C64_KEYCODE_G_SHIFT = {0xf7, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_B_SHIFT = {0xf7, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_H_SHIFT = {0xf7, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_U_SHIFT = {0xf7, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_V_SHIFT = {0xf7, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_I_SHIFT = {0xef, 0xfd, 0x01};
static const CodeTriple C64_KEYCODE_J_SHIFT = {0xef, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_M_SHIFT = {0xef, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_K_SHIFT = {0xef, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_O_SHIFT = {0xef, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_N_SHIFT = {0xef, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_P_SHIFT = {0xdf, 0xfd, 0x01};
static const CodeTriple C64_KEYCODE_L_SHIFT = {0xdf, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_Q_SHIFT = {0x7f, 0xbf, 0x01};
static const CodeTriple C64_KEYCODE_QUOTEDBL = {0x7f, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_PERCENT = {0xfb, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_AMPERSAND = {0xfb, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_LEFTPAREN = {0xf7, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_RIGHTPAREN = {0xef, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_GREATER = {0xdf, 0xef, 0x01};
static const CodeTriple C64_KEYCODE_QUESTION = {0xbf, 0x7f, 0x01};
static const CodeTriple C64_KEYCODE_PLUS = {0xdf, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_ASTERISK = {0xbf, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_SLASH = {0xbf, 0x7f, 0x00};
static const CodeTriple C64_KEYCODE_EQUALS = {0xbf, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_COLON = {0xdf, 0xdf, 0x00};
static const CodeTriple C64_KEYCODE_SEMICOLON = {0xbf, 0xfb, 0x00};
static const CodeTriple C64_KEYCODE_EXCLAIM = {0x7f, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_AT = {0xdf, 0xbf, 0x00};
static const CodeTriple C64_KEYCODE_HASH = {0xfd, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_QUOTE = {0xf7, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_HOME = {0xbf, 0xf7, 0x00};
static const CodeTriple C64_KEYCODE_CLR = {0xbf, 0xf7, 0x01};
static const CodeTriple C64_KEYCODE_DEL = {0xfe, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_INS = {0xfe, 0xfe, 0x01};
static const CodeTriple C64_KEYCODE_LEFTBRACKET = {0xdf, 0xdf, 0x01};
static const CodeTriple C64_KEYCODE_RIGHTBRACKET = {0xbf, 0xfb, 0x01};
static const CodeTriple C64_KEYCODE_LEFTARROW = {0x7f, 0xfd, 0x00};
static const CodeTriple C64_KEYCODE_POUND = {0xbf, 0xfe, 0x00};
static const CodeTriple C64_KEYCODE_UPARROW = {0xbf, 0xbf, 0x00};

struct KeyMapEntry {
  const char *keyId;
  bool shift;
  bool ctrl;
  bool commodore;
  CodeTriple code;
};

// external commands that can be triggered by the extra buttons of the web
// keyboard. The names are the key ids of the buttons ("char:<name>") and the
// command names of the "extcmd" websocket messages.
struct ExtCmdMapEntry {
  const char *name;
  ExtCmd cmd;
  uint8_t param0;
};

static const ExtCmdMapEntry extCmdMap[] = {
    {"RESET", ExtCmd::RESET, 0},
    {"LOAD", ExtCmd::LOAD, 0},
    {"SAVE", ExtCmd::SAVE, 0},
    {"LIST", ExtCmd::LIST, 0},
    {"RESTORE", ExtCmd::RESTORE, 0},
    // the RESTORE key of the web keyboard uses the key id of the PageUp key
    {"PageUp", ExtCmd::RESTORE, 0},
    {"INCVOLUME", ExtCmd::INCVOLUME, 10},
    {"DECVOLUME", ExtCmd::DECVOLUME, 10},
    {"JOYMODE1", ExtCmd::JOYSTICKMODE1, 0},
    {"JOYMODE2", ExtCmd::JOYSTICKMODE2, 0},
    {"JOYOFF", ExtCmd::JOYSTICKMODEOFF, 0},
    {"PAUSE", ExtCmd::PAUSE, 0},
    {"PERF", ExtCmd::SWITCHPERF, 0},
    {"DISPMODE", ExtCmd::SPECIAL1, 0},
    {"ATTACHD64", ExtCmd::ATTACHD64, 0},
    {"DETACHD64", ExtCmd::DETACHD64, 0},
    {"POWEROFF", ExtCmd::POWEROFF, 0},
};

// returns the command table entry for a key id ("char:NAME") or a command name
// ("NAME"), nullptr if the name is unknown
static const ExtCmdMapEntry *findExtCmd(const char *name) {
  if (!name) {
    return nullptr;
  }
  if (strncmp(name, "char:", 5) == 0) {
    name += 5;
  }
  for (const auto &entry : extCmdMap) {
    if (strcmp(entry.name, name) == 0) {
      return &entry;
    }
  }
  return nullptr;
}

// Vollständige Mapping-Tabelle nach deiner Liste
static const KeyMapEntry c64KeyMap[] = {
    // ========================
    // characters
    // ========================
    {"char:a", false, false, false, {C64_KEYCODE_A}},
    {"char:A", true, false, false, {C64_KEYCODE_A_SHIFT}},
    {"char:b", false, false, false, {C64_KEYCODE_B}},
    {"char:B", true, false, false, {C64_KEYCODE_B_SHIFT}},
    {"char:c", false, false, false, {C64_KEYCODE_C}},
    {"char:C", true, false, false, {C64_KEYCODE_C_SHIFT}},
    {"char:d", false, false, false, {C64_KEYCODE_D}},
    {"char:D", true, false, false, {C64_KEYCODE_D_SHIFT}},
    {"char:e", false, false, false, {C64_KEYCODE_E}},
    {"char:E", true, false, false, {C64_KEYCODE_E_SHIFT}},
    {"char:f", false, false, false, {C64_KEYCODE_F}},
    {"char:F", true, false, false, {C64_KEYCODE_F_SHIFT}},
    {"char:g", false, false, false, {C64_KEYCODE_G}},
    {"char:G", true, false, false, {C64_KEYCODE_G_SHIFT}},
    {"char:h", false, false, false, {C64_KEYCODE_H}},
    {"char:H", true, false, false, {C64_KEYCODE_H_SHIFT}},
    {"char:i", false, false, false, {C64_KEYCODE_I}},
    {"char:I", true, false, false, {C64_KEYCODE_I_SHIFT}},
    {"char:j", false, false, false, {C64_KEYCODE_J}},
    {"char:J", true, false, false, {C64_KEYCODE_J_SHIFT}},
    {"char:k", false, false, false, {C64_KEYCODE_K}},
    {"char:K", true, false, false, {C64_KEYCODE_K_SHIFT}},
    {"char:l", false, false, false, {C64_KEYCODE_L}},
    {"char:L", true, false, false, {C64_KEYCODE_L_SHIFT}},
    {"char:m", false, false, false, {C64_KEYCODE_M}},
    {"char:M", true, false, false, {C64_KEYCODE_M_SHIFT}},
    {"char:n", false, false, false, {C64_KEYCODE_N}},
    {"char:N", true, false, false, {C64_KEYCODE_N_SHIFT}},
    {"char:o", false, false, false, {C64_KEYCODE_O}},
    {"char:O", true, false, false, {C64_KEYCODE_O_SHIFT}},
    {"char:p", false, false, false, {C64_KEYCODE_P}},
    {"char:P", true, false, false, {C64_KEYCODE_P_SHIFT}},
    {"char:q", false, false, false, {C64_KEYCODE_Q}},
    {"char:Q", true, false, false, {C64_KEYCODE_Q_SHIFT}},
    {"char:r", false, false, false, {C64_KEYCODE_R}},
    {"char:R", true, false, false, {C64_KEYCODE_R_SHIFT}},
    {"char:s", false, false, false, {C64_KEYCODE_S}},
    {"char:S", true, false, false, {C64_KEYCODE_S_SHIFT}},
    {"char:t", false, false, false, {C64_KEYCODE_T}},
    {"char:T", true, false, false, {C64_KEYCODE_T_SHIFT}},
    {"char:u", false, false, false, {C64_KEYCODE_U}},
    {"char:U", true, false, false, {C64_KEYCODE_U_SHIFT}},
    {"char:v", false, false, false, {C64_KEYCODE_V}},
    {"char:V", true, false, false, {C64_KEYCODE_V_SHIFT}},
    {"char:w", false, false, false, {C64_KEYCODE_W}},
    {"char:W", true, false, false, {C64_KEYCODE_W_SHIFT}},
    {"char:x", false, false, false, {C64_KEYCODE_X}},
    {"char:X", true, false, false, {C64_KEYCODE_X_SHIFT}},
    {"char:y", false, false, false, {C64_KEYCODE_Y}},
    {"char:Y", true, false, false, {C64_KEYCODE_Y_SHIFT}},
    {"char:z", false, false, false, {C64_KEYCODE_Z}},
    {"char:Z", true, false, false, {C64_KEYCODE_Z_SHIFT}},

    // ========================
    // numbers
    // ========================
    {"char:1", false, false, false, {C64_KEYCODE_1}},
    {"char:2", false, false, false, {C64_KEYCODE_2}},
    {"char:3", false, false, false, {C64_KEYCODE_3}},
    {"char:4", false, false, false, {C64_KEYCODE_4}},
    {"char:5", false, false, false, {C64_KEYCODE_5}},
    {"char:6", false, false, false, {C64_KEYCODE_6}},
    {"char:7", false, false, false, {C64_KEYCODE_7}},
    {"char:8", false, false, false, {C64_KEYCODE_8}},
    {"char:9", false, false, false, {C64_KEYCODE_9}},
    {"char:0", false, false, false, {C64_KEYCODE_0}},

    // shifted numbers
    {"char:!", false, false, false, {C64_KEYCODE_EXCLAIM}},    // !
    {"char:\"", false, false, false, {C64_KEYCODE_QUOTEDBL}},  // "
    {"char:#", false, false, false, {C64_KEYCODE_HASH}},       // #
    {"char:$", false, false, false, {C64_KEYCODE_DOLLAR}},     // $
    {"char:%", false, false, false, {C64_KEYCODE_PERCENT}},    // %
    {"char:&", false, false, false, {C64_KEYCODE_AMPERSAND}},  // &
    {"char:'", false, false, false, {C64_KEYCODE_QUOTE}},      // '
    {"char:(", false, false, false, {C64_KEYCODE_LEFTPAREN}},  // (
    {"char:)", false, false, false, {C64_KEYCODE_RIGHTPAREN}}, // )

    // ========================
    // special keys
    // ========================
    {"char:Enter", false, false, false, {C64_KEYCODE_RETURN}},
    {"char:Delete", false, false, false, {C64_KEYCODE_DEL}},
    {"char:Insert", false, false, false, {C64_KEYCODE_INS}},
    {"char:Backspace", false, false, false, {C64_KEYCODE_BACKSPACE}},
    {"char:F12", false, false, false, {C64_KEYCODE_CLR}},
    {"char:Home", false, false, false, {C64_KEYCODE_HOME}},
    {"char:Escape", false, false, false, {C64_KEYCODE_BREAK}},
    {"char:°", false, false, false, {C64_KEYCODE_UPARROW}},
    {"char: ", false, false, false, {C64_KEYCODE_SPACE}},
    {"char:-", false, false, false, {C64_KEYCODE_MINUS}},
    {"char:+", false, false, false, {C64_KEYCODE_PLUS}},
    {"char:=", false, false, false, {C64_KEYCODE_EQUALS}},
    {"char:[", false, false, false, {C64_KEYCODE_LEFTBRACKET}},
    {"char:]", false, false, false, {C64_KEYCODE_RIGHTBRACKET}},
    {"char:;", false, false, false, {C64_KEYCODE_SEMICOLON}},
    {"char:,", false, false, false, {C64_KEYCODE_COMMA}},
    {"char:.", false, false, false, {C64_KEYCODE_PERIOD}},
    {"char:/", false, false, false, {C64_KEYCODE_SLASH}},
    {"char:>", false, false, false, {C64_KEYCODE_GREATER}},
    {"char:<", false, false, false, {C64_KEYCODE_LESS}},
    {"char:?", false, false, false, {C64_KEYCODE_QUESTION}},
    {"char:@", false, false, false, {C64_KEYCODE_AT}},
    {"char:*", false, false, false, {C64_KEYCODE_ASTERISK}},
    {"char:£", false, false, false, {C64_KEYCODE_POUND}},
    {"char::", false, false, false, {C64_KEYCODE_COLON}},

    // ========================
    // arrow keys
    // ========================
    {"char:ArrowRight", false, false, false, {C64_KEYCODE_RIGHT}},
    {"char:ArrowLeft", false, false, false, {C64_KEYCODE_LEFT}},
    {"char:ArrowDown", false, false, false, {C64_KEYCODE_DOWN}},
    {"char:ArrowUp", false, false, false, {C64_KEYCODE_UP}},

    // ========================
    // function keys
    // ========================
    {"char:F1", false, false, false, {C64_KEYCODE_F1}},
    {"char:F2", false, false, false, {C64_KEYCODE_F2}},
    {"char:F3", false, false, false, {C64_KEYCODE_F3}},
    {"char:F4", false, false, false, {C64_KEYCODE_F4}},
    {"char:F5", false, false, false, {C64_KEYCODE_F5}},
    {"char:F6", false, false, false, {C64_KEYCODE_F6}},
    {"char:F7", false, false, false, {C64_KEYCODE_F7}},
    {"char:F8", false, false, false, {C64_KEYCODE_F8}},
};

WebKB::~WebKB() {
  if (ws) {
    ws->closeAll();
    delete ws;
    ws = nullptr;
  }
}

void WebKB::init() {
  if (queueSem == nullptr) {
    queueSem = xSemaphoreCreateBinary();
    xSemaphoreGive(queueSem);
  }

  // called as soon as WiFi is connected (or immediately, if it already is)
  auto onWifiConnected = [this]() {
    // give the IP address OSD some time before the next command runs
    ExtCmdQueue::ExternalCmd extcmd{};
    extcmd.cmd = ExtCmd::WAIT;
    extcmd.param[0] = 150;
    ExtCmdQueue::getInstance().push(extcmd);
    printIPAddress();
    startWebServer();
  };

  // WiFi is initialized by C64Emu; start the web server as soon as the
  // connection is up (addConnectedCallback() does not execute the callback for
  // an already established connection, hence the extra check).
  WiFiManager *wifi = WiFiManager::getInstance();
  wifi->addConnectedCallback(onWifiConnected);
  if (wifi->isConnected()) {
    onWifiConnected();
  }
}

void WebKB::printIPAddress() { WiFiManager::displayIPAddress(); }

void WebKB::startWebServer() {
  if (ws) {
    // already started (callback may fire more than once)
    return;
  }

  PlatformManager::getInstance().log(LOG_INFO, TAG, "Starting web server...");

  AsyncWebServer *server = WiFiManager::getInstance()->getServer();
  if (!server) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "No web server available");
    return;
  }

  ws = new AsyncWebSocket("/ws");

  ws->onEvent([this](AsyncWebSocket *srv, AsyncWebSocketClient *client,
                     AwsEventType type, void *arg, uint8_t *data, size_t len) {
    if (type == WS_EVT_DATA) {
      handleWebsocketMessage(arg, data, len);
    }
  });

  server->addHandler(ws);

  server->on("/", HTTP_GET, [](AsyncWebServerRequest *req) {
    req->send(200, "text/html", HTMLCSSKB_html, HTMLCSSKB_html_len);
  });

  server->begin();

  PlatformManager::getInstance().log(LOG_INFO, TAG, "Webserver started.");
}

// ----------------------------------------------------
// Dashboard → Emulator
// ----------------------------------------------------
void WebKB::handleWebsocketMessage(void *arg, uint8_t *data, size_t len) {
  AwsFrameInfo *info = (AwsFrameInfo *)arg;
  if (info->opcode != WS_TEXT)
    return;

  // parse JSON
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, data, len);
  if (err)
    return;

  // debug log
  String jsonStr;
  serializeJson(doc, jsonStr);
  PlatformManager::getInstance().log(LOG_DEBUG, TAG, jsonStr.c_str());

  // return, if type is missing
  const char *type = doc["type"] | "";
  if (strlen(type) == 0)
    return;

  // external command, e.g. {"type":"extcmd","cmd":"ATTACHD64","name":"disk"}
  if (strcmp(type, "extcmd") == 0) {
    const char *cmdName = doc["cmd"] | "";
    const char *text = doc["name"] | "";
    if (!processExtCmd(cmdName, text)) {
      PlatformManager::getInstance().log(LOG_WARN, TAG, "unknown extcmd %s",
                                         cmdName);
    }
    return;
  }

  if (!doc["keys"].is<JsonObject>())
    return;

  JsonObject keyObj = doc["keys"];

  // read chars
  const char *ch = keyObj["chars"];

  // check if chars exist
  if (ch != nullptr && ch[0] != '\0') {

    bool shift = keyObj["modifiers"]["shift"] | false;
    bool ctrl = keyObj["modifiers"]["ctrl"] | false;
    bool comm = keyObj["modifiers"]["commodore"] | false;

    char buffer[32];
    snprintf(buffer, sizeof(buffer), "char:%s", ch);
    PlatformManager::getInstance().log(LOG_DEBUG, TAG, "Searching key %s",
                                       buffer);

    processSingleKey(type, buffer, shift, ctrl, comm);
  }
}

// ----------------------------------------------------
// external commands
// ----------------------------------------------------
bool WebKB::processExtCmd(const char *name, const char *text) {
  const ExtCmdMapEntry *entry = findExtCmd(name);
  if (!entry) {
    return false;
  }

  ExtCmdQueue::ExternalCmd extcmd{};
  extcmd.cmd = entry->cmd;
  extcmd.param[0] = entry->param0;
  if (text && text[0]) {
    // text parameter (file name), starts at param[2] (buffer position 4)
    size_t len = strlen(text);
    if (len > sizeof(extcmd.param) - 3) {
      len = sizeof(extcmd.param) - 3;
    }
    memcpy(&extcmd.param[2], text, len);
    extcmd.param[2 + len] = '\0';
  }
  if (!ExtCmdQueue::getInstance().push(extcmd)) {
    PlatformManager::getInstance().log(
        LOG_ERROR, TAG, "extcmd queue full, %s dropped", entry->name);
    return true;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG, "extcmd %s queued",
                                     entry->name);
  return true;
}

void WebKB::processSingleKey(const char *type, const char *keyId, bool shift,
                             bool ctrl, bool comm) {
  // return, if there's no char or keycode
  if (!keyId)
    return;

  CodeTriple code = {0xff, 0xff, 0xff};

  // check for shiftlock and toggle status
  if ((strcmp(keyId, "char:Capslock") == 0) &&
      (strcmp(type, "key-down") == 0)) {
    shiftlock = !shiftlock;
    return;
  }

  // check for external commands, only on key-down
  if (strcmp(type, "key-down") == 0) {
    if (processExtCmd(keyId, nullptr)) {
      return;
    }
  }

  // search in keymap
  bool found = false;
  for (const auto &entry : c64KeyMap) {
    if (strcmp(entry.keyId, keyId) == 0 && entry.shift == shift &&
        entry.ctrl == ctrl && entry.commodore == comm) {
      code = entry.code;
      found = true;
      break;
    }
  }

  // key found in keymap -> put it in queue
  if (found) {

    PlatformManager::getInstance().log(LOG_DEBUG, TAG, "keycodes: %d %d",
                                       std::get<0>(code), std::get<1>(code));

    // set register for key down
    if (strcmp(type, "key-down") == 0) {

      if (xSemaphoreTake(queueSem, portMAX_DELAY) == pdTRUE) {
        uint8_t shiftcode = std::get<2>(code);
        if (shiftlock)
          shiftcode |= 0x01;
        eventQueue.emplace(std::get<1>(code), std::get<0>(code), shiftcode);
        xSemaphoreGive(queueSem);
      }

    } else if (strcmp(type, "key-up") == 0) {
      // key release → all bits to 0xff
      if (xSemaphoreTake(queueSem, portMAX_DELAY) == pdTRUE) {
        eventQueue.emplace(0xff, 0xff, 0x00);
        xSemaphoreGive(queueSem);
      }
    }
  }
}

void WebKB::scanKeyboard() {

  // countdown
  if (currentKey.active && currentKey.holdTicks > 0) {
    currentKey.holdTicks--;
  }

  // if the key is still held, do nothing
  if (currentKey.active && currentKey.holdTicks > 0) {
    return;
  }

  // otherwise check queue
  bool gotEvent = false;
  uint8_t _dc1, _dc0, _shift;

  if (xSemaphoreTake(queueSem, 0) == pdTRUE) {
    if (!eventQueue.empty()) {
      auto e = eventQueue.front();
      eventQueue.pop();
      gotEvent = true;
      std::tie(_dc1, _dc0, _shift) = e;
    }
    xSemaphoreGive(queueSem);
  }

  if (gotEvent) {
    if (_dc1 == 0xFF && _dc0 == 0xFF) {
      currentKey.active = false;
    } else {
      // key press
      currentKey.dc1 = _dc1;
      currentKey.dc0 = _dc0;
      currentKey.shift = _shift;
      currentKey.holdTicks = 3; // keep the key pressed for ~32 ms
      currentKey.active = true;
    }
  }

  // set registers
  if (currentKey.active) {
    setKBcodes(currentKey.dc1, currentKey.dc0);
    shiftctrlcode.store(currentKey.shift, std::memory_order_release);
  } else {
    setKBcodes(0xFF, 0xFF);
    shiftctrlcode.store(0, std::memory_order_release);
  }
}

#endif
