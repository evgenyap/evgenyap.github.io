#pragma once
#include <Arduino.h>
#include <pgmspace.h>
#include <mbedtls/base64.h>
#include <string.h>

// Original Chibi Focus Buddy sprite sheet: 10 poses, 64x80 pixels each.
// 4-bit indexed pixels, LZSS-compressed to keep flash usage small.
static constexpr uint8_t CHIBI_FRAME_COUNT = 10;
static constexpr uint8_t CHIBI_FRAME_W = 64;
static constexpr uint8_t CHIBI_FRAME_H = 80;
static constexpr uint16_t CHIBI_FRAME_PIXELS = 64 * 80;
static constexpr uint16_t CHIBI_FRAME_BYTES = (CHIBI_FRAME_PIXELS / 2);
static constexpr uint16_t CHIBI_PACKED_SIZE = CHIBI_FRAME_BYTES * CHIBI_FRAME_COUNT;
static constexpr uint16_t CHIBI_COMPRESSED_SIZE = 14513;
static constexpr uint16_t CHIBI_TRANSPARENT = 0xF81F;

static const uint16_t CHIBI_PALETTE[15] PROGMEM = {
  0xFF3C, 0xFEFB, 0xFEC3, 0xFE9B, 0xFD79,
  0xF557, 0xE5AC, 0xD617, 0xBC28, 0x9306,
  0x6A05, 0x6927, 0x4926, 0x3083, 0x0821
};

static const char CHIBI_LZSS_BASE64[] PROGMEM =
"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";

static uint8_t CHIBI_COMPRESSED[CHIBI_COMPRESSED_SIZE];
static uint8_t CHIBI_PACKED[CHIBI_PACKED_SIZE];

static bool decodeChibiSpriteData() {
  size_t decodedCompressed = 0;
  const size_t encodedLength = strlen(CHIBI_LZSS_BASE64);
  const int base64Result = mbedtls_base64_decode(
      CHIBI_COMPRESSED, sizeof(CHIBI_COMPRESSED), &decodedCompressed,
      reinterpret_cast<const unsigned char *>(CHIBI_LZSS_BASE64), encodedLength);
  if (base64Result != 0 || decodedCompressed != CHIBI_COMPRESSED_SIZE) return false;

  size_t inputPos = 0;
  size_t outputPos = 0;
  while (outputPos < CHIBI_PACKED_SIZE) {
    if (inputPos >= decodedCompressed) return false;
    const uint8_t flags = CHIBI_COMPRESSED[inputPos++];

    for (uint8_t bit = 0; bit < 8 && outputPos < CHIBI_PACKED_SIZE; ++bit) {
      if (flags & (0x80 >> bit)) {
        if (inputPos >= decodedCompressed) return false;
        CHIBI_PACKED[outputPos++] = CHIBI_COMPRESSED[inputPos++];
      } else {
        if (inputPos + 1 >= decodedCompressed) return false;
        const uint8_t b0 = CHIBI_COMPRESSED[inputPos++];
        const uint8_t b1 = CHIBI_COMPRESSED[inputPos++];
        const size_t distance = (((size_t)b0 << 4) | (b1 >> 4)) + 1;
        const size_t length = (b1 & 0x0F) + 3;
        if (distance > outputPos || outputPos + length > CHIBI_PACKED_SIZE) return false;
        for (size_t j = 0; j < length; ++j) {
          CHIBI_PACKED[outputPos] = CHIBI_PACKED[outputPos - distance];
          ++outputPos;
        }
      }
    }
  }
  return outputPos == CHIBI_PACKED_SIZE && inputPos == decodedCompressed;
}
