#if defined(PLATFORM_LINUX) || defined(_WIN32)
#include "C64Emu.h"
#ifdef PLATFORM_LINUX
#include "RestAPI.h"
#endif
#include "platform/PlatformFactory.h"
#include "platform/PlatformManager.h"

static const char *TAG = "c64linux";

int savedArgc = 0;
char **savedArgv = nullptr;

C64Emu c64Emu;

int main(int argc, char *argv[]) {
  savedArgc = argc;
  savedArgv = argv;

  int restPort = 8080;

  // parse arguments
  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "-scale" && i + 1 < argc) {
      std::string val(argv[i + 1]);
      if (val == "full") {
        Config::FULLSCREEN = true;
      } else {
        int num = std::atoi(val.c_str());
        if (num >= 1 && num <= 8) {
          Config::LCDSCALE = num;
        }
      }
      i++;
    } else if (std::string(argv[i]) == "-port" && i + 1 < argc) {
#ifdef PLATFORM_LINUX
      int val = std::atoi(argv[i + 1]);
      if (val > 0 && val < 65536) {
        restPort = val;
      }
      i++;
#endif
    }
  }

  // init platform manager
  PlatformManager::initialize(PlatformNS::create());

  // start emulator
  try {
    c64Emu.setup();

#ifdef PLATFORM_LINUX
    // start REST API server
    RestAPI *restAPI = new RestAPI(&c64Emu.cpu, restPort);
    restAPI->start();
#endif
  } catch (const std::exception &e) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "setup() failed: %s",
                                       e.what());
    return EXIT_FAILURE;
  } catch (...) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "setup() failed (unknown exception)");
    return EXIT_FAILURE;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG, "starting emulator");
  while (true) {
    c64Emu.loop();
  }
}
#endif
