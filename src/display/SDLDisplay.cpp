#include "../Config.h"
#ifdef USE_SDL_DISPLAY
#include "../roms/RomSet.h"
#include "BitmapUtils.h"
#include "SDLDisplay.h"
#include "icon_data.h"
#include <SDL2/SDL.h>

void drawChar(SDL_Renderer *ren, uint16_t c, uint16_t x, uint16_t y,
              uint8_t charpixsize) {
  const uint8_t *glyph = &RomSet::get().charset()[c * 8];
  SDL_SetRenderDrawColor(ren, 200, 200, 200, 255);
  for (uint8_t row = 0; row < 8; row++) {
    uint8_t bits = glyph[row];
    for (uint8_t col = 0; col < 8; col++) {
      if (bits & (1 << (7 - col))) {
        SDL_Rect pixel = {x + col * charpixsize, y + row * charpixsize,
                          charpixsize, charpixsize};
        SDL_RenderFillRect(ren, &pixel);
      }
    }
  }
}

SDLDisplay::SDLDisplay() {}

SDLDisplay::~SDLDisplay() {
  if (texture) {
    SDL_DestroyTexture(texture);
  }
  if (renderer) {
    SDL_DestroyRenderer(renderer);
  }
  if (window) {
    SDL_DestroyWindow(window);
  }
  SDL_Quit();
}

static void setWindowIcon(SDL_Window *window) {
  SDL_RWops *rw = SDL_RWFromMem(thmic64_bmp, thmic64_bmp_len);
  if (!rw) {
    SDL_Log("RWops error: %s", SDL_GetError());
    return;
  }
  SDL_Surface *icon = SDL_LoadBMP_RW(rw, 1);
  if (!icon) {
    SDL_Log("could not load icon array: %s", SDL_GetError());
    return;
  }
  SDL_SetWindowIcon(window, icon);
  SDL_FreeSurface(icon);
}

void SDLDisplay::init() {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    throw std::runtime_error("SDL_Init failed");
  }
  uint32_t windowFlags = SDL_WINDOW_SHOWN;
  if (Config::FULLSCREEN) {
    // borderless fullscreen: the logical size set below takes care of the
    // scaling, and the attach disk window can still be shown on top
    windowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
  }
  window = SDL_CreateWindow("T-HMI-C64 Emulator", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED,
                            Config::LCDWIDTH * Config::LCDSCALE,
                            Config::LCDHEIGHT * Config::LCDSCALE, windowFlags);
  if (!window) {
    throw std::runtime_error("SDL_CreateWindow failed");
  }
  setWindowIcon(window);
  renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
  if (!renderer) {
    throw std::runtime_error("SDL_CreateRenderer failed");
  }
  SDL_RenderSetLogicalSize(renderer, Config::LCDWIDTH, Config::LCDHEIGHT);
  texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                              SDL_TEXTUREACCESS_STREAMING, 320, 200);
  if (!texture) {
    throw std::runtime_error("SDL_CreateTexture failed");
  }
  bitmap16 = new uint16_t[320 * 200];
}

static inline void setDrawColor565(SDL_Renderer *r, uint16_t c) {
  uint8_t R = ((c >> 11) & 0x1F) * 255 / 31;
  uint8_t G = ((c >> 5) & 0x3F) * 255 / 63;
  uint8_t B = (c & 0x1F) * 255 / 31;
  SDL_SetRenderDrawColor(r, R, G, B, 255);
}

void SDLDisplay::drawFrame(uint8_t frameColor) {
  uint16_t frameColor16 = c64Colors[frameColor];
  setDrawColor565(renderer, frameColor16);
  SDL_Rect top{0, 0, Config::LCDWIDTH, BORDERHEIGHT};
  SDL_RenderFillRect(renderer, &top);
  SDL_Rect bottom{0, BORDERHEIGHT + 200, Config::LCDWIDTH, BORDERHEIGHT};
  SDL_RenderFillRect(renderer, &bottom);
  SDL_Rect left{0, BORDERHEIGHT, BORDERWIDTH, 200};
  SDL_RenderFillRect(renderer, &left);
  SDL_Rect right{BORDERWIDTH + 320, BORDERHEIGHT, BORDERWIDTH, 200};
  SDL_RenderFillRect(renderer, &right);
}

void SDLDisplay::drawSpriteNumbers() {
  if (!currentVicreg) {
    return;
  }
  const uint8_t *vicreg = currentVicreg;
  uint8_t spritesEnabled = vicreg[0x15];
  uint8_t spritesDoubleY = vicreg[0x17];
  uint8_t spritesDoubleX = vicreg[0x1d];
  for (uint8_t nr = 0; nr < 8; nr++) {
    uint8_t bitval = 1 << nr;
    if (!(spritesEnabled & bitval)) {
      continue;
    }
    int16_t spriteWidth = (spritesDoubleX & bitval) ? 48 : 24;
    int16_t spriteHeight = (spritesDoubleY & bitval) ? 42 : 21;
    int16_t spriteX = (int16_t)vicreg[nr * 2] - 24;
    if (vicreg[0x10] & bitval) {
      spriteX += 256;
    }
    int16_t spriteY = (int16_t)vicreg[nr * 2 + 1] - 50;
    // skip sprites that are completely outside the visible area
    if ((spriteX + spriteWidth <= 0) || (spriteX >= 320) ||
        (spriteY + spriteHeight <= 0) || (spriteY >= 200)) {
      continue;
    }
    // draw the number at the top right of the sprite and keep it visible
    int16_t x = spriteX + spriteWidth - 8;
    int16_t y = spriteY;
    if (x < 0) {
      x = 0;
    } else if (x > 312) {
      x = 312;
    }
    if (y < 0) {
      y = 0;
    } else if (y > 192) {
      y = 192;
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_Rect background{BORDERWIDTH + x, BORDERHEIGHT + y, 8, 8};
    SDL_RenderFillRect(renderer, &background);
    drawChar(renderer, (uint16_t)('0' + nr), BORDERWIDTH + x, BORDERHEIGHT + y,
             1);
  }
}

void SDLDisplay::drawBitmap(const uint8_t *bitmap, const uint8_t *vicreg) {
  currentVicreg = vicreg;
  drawBitmap(bitmap);
}

void SDLDisplay::drawBitmap(const uint8_t *bitmap) {
  BitmapUtils::getBitmap(bitmap, bitmap16, c64Colors, 320 * 200);
  SDL_UpdateTexture(texture, nullptr, bitmap16, 320 * sizeof(uint16_t));
  SDL_Rect dst{BORDERWIDTH, BORDERHEIGHT, 320, 200};
  SDL_RenderCopy(renderer, texture, nullptr, &dst);
  if (showSpriteNumbers) {
    drawSpriteNumbers();
  }
  SDL_RenderPresent(renderer);
}

void SDLDisplay::setSpecial2() {
  showSpriteNumbers = !showSpriteNumbers;
  SDL_Log("sprite numbers %s", showSpriteNumbers ? "on" : "off");
}
#endif
