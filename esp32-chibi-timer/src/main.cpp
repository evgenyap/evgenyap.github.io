#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "chibi_sprites.h"

// LILYGO T-Display-S3, standard (non-touch) version.
// Pin map and parallel display setup follow the official LilyGO example.
static constexpr int PIN_LCD_POWER = 15;
static constexpr int PIN_LCD_BL = 38;
static constexpr int PIN_BTN_A = 0;   // BOOT button
static constexpr int PIN_BTN_B = 14;  // User button

Arduino_DataBus *bus = new Arduino_ESP32PAR8Q(
    7, 6, 8, 9,             // DC, CS, WR, RD
    39, 40, 41, 42, 45, 46, 47, 48); // D0..D7

Arduino_GFX *gfx = new Arduino_ST7789(
    bus, 5, 0, true, 170, 320, 35, 0, 35, 0);

// ---------- Palette ----------
uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return gfx->color565(r, g, b);
}

uint16_t C_BG, C_CARD, C_INK, C_MUTED, C_PINK, C_PINK_DARK;
uint16_t C_GOLD, C_GOLD_DARK, C_SKIN, C_SKIN_SHADE, C_HAIR;
uint16_t C_HAIR_DARK, C_GREEN, C_GREEN_DARK, C_CREAM, C_WHITE;
uint16_t C_MINT, C_BLUE, C_SHADOW;

// ---------- Timer model ----------
enum TimerState : uint8_t { TIMER_IDLE, TIMER_RUNNING, TIMER_PAUSED };
enum Pose : uint8_t { POSE_IDLE, POSE_WAVE, POSE_RUN, POSE_STUDY,
                      POSE_LOOK, POSE_CHEER, POSE_STRETCH, POSE_REST };

TimerState timerState = TIMER_IDLE;
Pose currentPose = POSE_IDLE;

bool pomodoroMode = false;
bool pomodoroBreak = false;
bool celebrating = false;

uint16_t customMinutes = 25;
uint8_t focusMinutes = 25;
uint8_t completedPomodoros = 0;

uint32_t remainingSeconds = 25UL * 60UL;
uint32_t segmentSeconds = 25UL * 60UL;
uint32_t lastSecondTick = 0;
uint32_t nextGlanceAt = 0;
uint32_t poseDeadline = 0;
uint32_t lastFrameAt = 0;
uint32_t speechUntil = 0;
char speech[30] = "Privet! Poekhali!";

uint8_t celebrationStage = 0;
uint32_t celebrationStageAt = 0;

// ---------- Buttons ----------
struct Button {
  uint8_t pin;
  bool lastRaw;
  bool stable;
  uint32_t changedAt;
  uint32_t pressedAt;
  bool longHandled;
};

Button buttonA{PIN_BTN_A, HIGH, HIGH, 0, 0, false};
Button buttonB{PIN_BTN_B, HIGH, HIGH, 0, 0, false};

void onButtonAShort();
void onButtonALong();
void onButtonBShort();
void onButtonBLong();

void pollButton(Button &button, uint32_t now,
                void (*shortAction)(), void (*longAction)()) {
  const bool raw = digitalRead(button.pin);

  if (raw != button.lastRaw) {
    button.lastRaw = raw;
    button.changedAt = now;
  }

  if ((uint32_t)(now - button.changedAt) >= 28 && raw != button.stable) {
    button.stable = raw;

    if (button.stable == LOW) {
      button.pressedAt = now;
      button.longHandled = false;
    } else if (!button.longHandled) {
      shortAction();
    }
  }

  if (button.stable == LOW && !button.longHandled &&
      (uint32_t)(now - button.pressedAt) >= 700) {
    button.longHandled = true;
    longAction();
  }
}

// ---------- Small helpers ----------
void setPose(Pose pose, uint32_t durationMs = 0) {
  currentPose = pose;
  poseDeadline = durationMs ? millis() + durationMs : 0;
}

void say(const char *text, uint32_t durationMs = 2200) {
  strncpy(speech, text, sizeof(speech) - 1);
  speech[sizeof(speech) - 1] = '\0';
  speechUntil = millis() + durationMs;
}

uint32_t configuredSeconds() {
  return pomodoroMode ? (uint32_t)focusMinutes * 60UL
                      : (uint32_t)customMinutes * 60UL;
}

void loadConfiguredTime() {
  remainingSeconds = configuredSeconds();
  segmentSeconds = remainingSeconds;
  pomodoroBreak = false;
}

void beginCelebration(const char *message) {
  timerState = TIMER_IDLE;
  remainingSeconds = 0;
  pomodoroBreak = false;
  celebrating = true;
  celebrationStage = 0;
  celebrationStageAt = millis();
  say(message, 2500);
  setPose(POSE_CHEER);
}

void startTimer() {
  const uint32_t now = millis();

  if (celebrating) {
    celebrating = false;
    loadConfiguredTime();
  }

  if (timerState == TIMER_PAUSED) {
    timerState = TIMER_RUNNING;
    lastSecondTick = now;
    say("Back to it!", 1300);
    if (pomodoroBreak) setPose(POSE_REST);
    else setPose(POSE_STUDY);
    return;
  }

  if (timerState == TIMER_IDLE) {
    if (remainingSeconds == 0) loadConfiguredTime();
    timerState = TIMER_RUNNING;
    segmentSeconds = remainingSeconds;
    lastSecondTick = now;
    nextGlanceAt = now + random(26000, 43000);
    say("You got this!", 1800);
    setPose(POSE_RUN, 1300);
  }
}

void pauseTimer() {
  timerState = TIMER_PAUSED;
  say("Tiny pause is OK.", 1700);
  setPose(POSE_REST);
}

void stopTimer() {
  if (timerState == TIMER_RUNNING || timerState == TIMER_PAUSED) {
    beginCelebration("Gordus toboi!");
  } else {
    loadConfiguredTime();
    say("Timer is ready.", 1500);
    setPose(POSE_IDLE);
  }
}

// ---------- Button actions ----------
void onButtonAShort() {
  if (timerState != TIMER_IDLE || celebrating) return;

  if (pomodoroMode) {
    focusMinutes += 5;
    if (focusMinutes > 60) focusMinutes = 15;
    remainingSeconds = (uint32_t)focusMinutes * 60UL;
    say("Focus length changed", 1500);
  } else {
    customMinutes += 5;
    if (customMinutes > 240) customMinutes = 5;
    remainingSeconds = (uint32_t)customMinutes * 60UL;
    say("Custom time changed", 1500);
  }
  segmentSeconds = remainingSeconds;
}

void onButtonALong() {
  if (timerState != TIMER_IDLE || celebrating) return;

  pomodoroMode = !pomodoroMode;
  loadConfiguredTime();
  if (pomodoroMode) say("Pomodoro mode!", 1800);
  else say("Custom timer mode", 1800);
  setPose(POSE_IDLE);
}

void onButtonBShort() {
  if (celebrating) {
    celebrating = false;
    loadConfiguredTime();
    setPose(POSE_REST);
    return;
  }

  if (timerState == TIMER_RUNNING) pauseTimer();
  else startTimer();
}

void onButtonBLong() {
  stopTimer();
}

// ---------- Timer and animation updates ----------
void updateTimer(uint32_t now) {
  if (timerState != TIMER_RUNNING) return;

  const uint32_t elapsedTicks = (uint32_t)(now - lastSecondTick) / 1000UL;
  if (elapsedTicks == 0) return;

  lastSecondTick += elapsedTicks * 1000UL;

  if (elapsedTicks >= remainingSeconds) {
    remainingSeconds = 0;

    if (pomodoroMode) {
      if (!pomodoroBreak) {
        completedPomodoros++;
        pomodoroBreak = true;
        const uint8_t breakMinutes = (completedPomodoros % 4 == 0) ? 15 : 5;
        remainingSeconds = (uint32_t)breakMinutes * 60UL;
        segmentSeconds = remainingSeconds;
        say(breakMinutes == 15 ? "Long break time!" : "Time to rest!", 2400);
        setPose(POSE_REST);
      } else {
        pomodoroBreak = false;
        remainingSeconds = (uint32_t)focusMinutes * 60UL;
        segmentSeconds = remainingSeconds;
        lastSecondTick = now;
        say("Another round?", 2200);
        setPose(POSE_RUN, 1300);
        nextGlanceAt = now + random(26000, 43000);
      }
    } else {
      beginCelebration("You did it! Sugoi!");
    }
  } else {
    remainingSeconds -= elapsedTicks;
  }
}

void updateAnimations(uint32_t now) {
  if (celebrating) {
    const uint32_t stageAge = now - celebrationStageAt;

    if (celebrationStage == 0 && stageAge >= 2100) {
      celebrationStage = 1;
      celebrationStageAt = now;
      say("And now... stretch!", 1700);
      setPose(POSE_STRETCH);
    } else if (celebrationStage == 1 && stageAge >= 1700) {
      celebrationStage = 2;
      celebrationStageAt = now;
      say("You earned a rest.", 2200);
      setPose(POSE_REST);
    } else if (celebrationStage == 2 && stageAge >= 2800) {
      celebrating = false;
      loadConfiguredTime();
      setPose(POSE_REST);
      say("See you next time!", 2000);
    }
    return;
  }

  if (poseDeadline && (int32_t)(now - poseDeadline) >= 0) {
    if (currentPose == POSE_WAVE) {
      setPose(POSE_IDLE);
    } else if (currentPose == POSE_RUN) {
      setPose(pomodoroBreak ? POSE_REST : POSE_STUDY);
    } else if (currentPose == POSE_LOOK) {
      setPose(POSE_STUDY);
      nextGlanceAt = now + random(28000, 47000);
    }
  }

  if (timerState == TIMER_RUNNING && !pomodoroBreak &&
      currentPose == POSE_STUDY && (int32_t)(now - nextGlanceAt) >= 0) {
    static const char *phrases[] = {
      "Rabotaesh?", "Ty spravishsya!", "Ya v tebya veryu!",
      "Vot eto temp!", "Eshche nemnozhko!", "Ne zabud dyshat!",
      "Molodets!", "Tiny steps count!"
    };
    say(phrases[random(0, 8)], 2100);
    setPose(POSE_LOOK, 2100);
  }

  if (timerState == TIMER_PAUSED && currentPose != POSE_REST) {
    setPose(POSE_REST);
  }
}

// ---------- Drawing helpers ----------
void textAt(int16_t x, int16_t y, const char *text,
            uint16_t color, uint8_t size = 1) {
  gfx->setTextSize(size);
  gfx->setTextColor(color, C_CARD);
  gfx->setCursor(x, y);
  gfx->print(text);
}

void drawBubble() {
  if ((int32_t)(millis() - speechUntil) >= 0) return;

  gfx->fillRoundRect(8, 4, 157, 22, 6, C_WHITE);
  gfx->drawRoundRect(8, 4, 157, 22, 6, C_PINK);
  gfx->fillTriangle(145, 25, 155, 25, 150, 30, C_WHITE);

  gfx->setTextSize(1);
  gfx->setTextColor(C_INK, C_WHITE);
  gfx->setCursor(15, 11);
  gfx->print(speech);
}

void drawTimerPanel() {
  // Dusty mauve study nook, inspired by the preferred pink pixel-art UI.
  const uint16_t WALL = rgb(211, 171, 183);
  const uint16_t WALL_DARK = rgb(167, 126, 146);
  const uint16_t WINDOW = rgb(61, 65, 92);
  const uint16_t WINDOW_LIGHT = rgb(126, 129, 158);
  const uint16_t CURTAIN = rgb(184, 133, 154);
  const uint16_t SHELF = rgb(92, 54, 74);
  const uint16_t LEAF = rgb(91, 119, 94);
  const uint16_t LEAF_LIGHT = rgb(137, 154, 118);
  const uint16_t DESK = rgb(116, 72, 86);
  const uint16_t DESK_LIGHT = rgb(185, 132, 145);
  const uint16_t CARD = rgb(126, 82, 103);
  const uint16_t CARD_EDGE = rgb(238, 199, 205);
  const uint16_t TXT = rgb(255, 235, 231);
  const uint16_t TXT_MUTED = rgb(226, 190, 200);
  const uint16_t PINK = rgb(240, 145, 169);

  gfx->fillScreen(WALL);

  // Pixel window and night sky on the right half.
  gfx->fillRect(205, 28, 102, 91, WALL_DARK);
  gfx->fillRect(210, 32, 92, 83, WINDOW);
  gfx->fillRect(214, 36, 84, 75, rgb(73, 78, 111));
  gfx->fillRect(214, 76, 84, 35, rgb(89, 84, 119));
  gfx->drawFastVLine(255, 36, 75, WINDOW_LIGHT);
  gfx->drawFastHLine(214, 74, 84, WINDOW_LIGHT);
  gfx->fillRect(218, 41, 5, 5, rgb(255, 218, 174));
  gfx->fillRect(282, 53, 5, 5, rgb(255, 218, 174));
  gfx->fillRect(269, 89, 4, 4, rgb(255, 218, 174));
  gfx->fillRect(231, 91, 3, 3, rgb(255, 224, 184));
  gfx->fillRect(242, 48, 2, 2, TXT);

  // Curtains.
  gfx->fillRect(198, 27, 8, 94, CURTAIN);
  gfx->fillRect(304, 27, 9, 94, CURTAIN);
  gfx->fillRect(200, 30, 2, 86, WALL_DARK);
  gfx->fillRect(307, 30, 2, 86, WALL_DARK);

  // Small picture frame and shelf with a potted plant.
  gfx->drawRect(174, 42, 18, 19, WALL_DARK);
  gfx->fillRect(177, 45, 12, 13, rgb(233, 193, 196));
  gfx->fillRect(180, 48, 6, 6, rgb(151, 108, 132));
  gfx->fillRect(170, 104, 35, 4, SHELF);
  gfx->fillRect(173, 108, 30, 3, DESK_LIGHT);
  gfx->fillRect(180, 90, 12, 14, rgb(153, 114, 139));
  gfx->fillRect(182, 87, 8, 4, rgb(236, 187, 200));
  gfx->fillRect(185, 79, 2, 10, LEAF);
  gfx->fillRect(178, 82, 7, 3, LEAF_LIGHT);
  gfx->fillRect(186, 75, 7, 4, LEAF);
  gfx->fillRect(191, 83, 7, 3, LEAF_LIGHT);
  gfx->fillRect(190, 89, 3, 7, LEAF);

  // Desk surface and front edge.
  gfx->fillRect(169, 145, 151, 9, DESK);
  gfx->fillRect(169, 145, 151, 3, DESK_LIGHT);
  gfx->fillRect(174, 154, 146, 8, rgb(82, 48, 67));

  // Tiny sleepy cat at the desk edge.
  gfx->fillRect(174, 135, 23, 10, rgb(235, 220, 216));
  gfx->fillRect(177, 131, 7, 7, rgb(235, 220, 216));
  gfx->fillRect(178, 128, 4, 6, rgb(99, 81, 92));
  gfx->fillRect(188, 128, 5, 8, rgb(99, 81, 92));
  gfx->fillRect(181, 139, 2, 1, rgb(80, 57, 69));
  gfx->fillRect(190, 139, 2, 1, rgb(80, 57, 69));

  // Mauve timer card.
  gfx->fillRoundRect(8, 30, 157, 130, 9, CARD);
  gfx->drawRoundRect(8, 30, 157, 130, 9, CARD_EDGE);
  gfx->setTextSize(1);
  gfx->setTextColor(TXT, CARD);
  gfx->setCursor(17, 40);
  gfx->print("FOCUS TIME!");

  gfx->setTextColor(TXT_MUTED, CARD);
  gfx->setCursor(17, 55);
  if (pomodoroMode) {
    gfx->print(pomodoroBreak ? "POMODORO / BREAK" : "POMODORO / FOCUS");
  } else {
    gfx->print("CUSTOM TIMER");
  }

  char timerText[8];
  const uint32_t mins = remainingSeconds / 60UL;
  const uint32_t secs = remainingSeconds % 60UL;
  snprintf(timerText, sizeof(timerText), "%02lu:%02lu",
           (unsigned long)mins, (unsigned long)secs);

  gfx->setTextSize(3);
  gfx->setTextColor(TXT, CARD);
  gfx->setCursor(15, 77);
  gfx->print(timerText);

  gfx->setTextSize(1);
  gfx->setTextColor(TXT_MUTED, CARD);
  gfx->setCursor(17, 111);
  if (celebrating) gfx->print("YOU DID AMAZING!");
  else if (timerState == TIMER_RUNNING && pomodoroBreak) gfx->print("REST AND RECHARGE");
  else if (timerState == TIMER_RUNNING) gfx->print("YOU ARE IN THE ZONE");
  else if (timerState == TIMER_PAUSED) gfx->print("PAUSED - TAKE A BREATH");
  else gfx->print("READY WHEN YOU ARE");

  gfx->drawRoundRect(17, 126, 138, 8, 4, rgb(168, 126, 146));
  float progress = 0.0f;
  if (segmentSeconds > 0) progress = 1.0f - ((float)remainingSeconds / (float)segmentSeconds);
  if (progress < 0.0f) progress = 0.0f;
  if (progress > 1.0f) progress = 1.0f;
  const int barWidth = (int)(134.0f * progress);
  if (barWidth > 0) gfx->fillRoundRect(19, 128, barWidth, 4, 2, PINK);

  gfx->setTextColor(TXT_MUTED, CARD);
  gfx->setCursor(17, 143);
  gfx->print("A: +5m  hold A: mode");
  gfx->setCursor(17, 153);
  gfx->print("B: start/pause  hold: stop");
}

// Character frames are kept in flash and expanded only when the pose changes.
static constexpr uint16_t CHIBI_SCREEN_W = CHIBI_FRAME_W * 2;
static constexpr uint16_t CHIBI_SCREEN_H = CHIBI_FRAME_H * 2;
static uint16_t chibiCanvas[CHIBI_SCREEN_W * CHIBI_SCREEN_H];
static bool chibiSpritesReady = false;
static uint8_t chibiCurrentFrame = 255;

void drawGirl(Pose pose, uint32_t now) {
  if (!chibiSpritesReady) return;

  uint8_t frame = 0;
  switch (pose) {
    case POSE_WAVE: frame = ((now / 180UL) & 1U) ? 1 : 0; break;
    case POSE_STUDY: frame = 2; break;
    case POSE_RUN: frame = ((now / 150UL) & 1U) ? 3 : 4; break;
    case POSE_LOOK: frame = 5; break;
    case POSE_CHEER: frame = 7; break;
    case POSE_STRETCH: frame = 8; break;
    case POSE_REST: frame = 9; break;
    case POSE_IDLE: frame = ((now % 5500UL) < 160UL) ? 6 : 0; break;
    default: frame = 0; break;
  }

  if (frame != chibiCurrentFrame) {
    const size_t frameOffset = (size_t)frame * CHIBI_FRAME_BYTES;
    for (uint16_t i = 0; i < CHIBI_FRAME_PIXELS; ++i) {
      const uint8_t packedByte = CHIBI_PACKED[frameOffset + (i >> 1)];
      const uint8_t paletteIndex = (i & 1U) ? (packedByte & 0x0F) : (packedByte >> 4);
      const uint16_t color = (paletteIndex == 15)
          ? CHIBI_TRANSPARENT
          : pgm_read_word(&CHIBI_PALETTE[paletteIndex]);

      const uint16_t x = i % CHIBI_FRAME_W;
      const uint16_t y = i / CHIBI_FRAME_W;
      const uint16_t dx = x * 2;
      const uint16_t dy = y * 2;
      const uint32_t dst = (uint32_t)dy * CHIBI_SCREEN_W + dx;
      chibiCanvas[dst] = color;
      chibiCanvas[dst + 1] = color;
      chibiCanvas[dst + CHIBI_SCREEN_W] = color;
      chibiCanvas[dst + CHIBI_SCREEN_W + 1] = color;
    }
    chibiCurrentFrame = frame;
  }

  gfx->draw16bitRGBBitmapWithTranColor(
      192, 42, chibiCanvas, CHIBI_TRANSPARENT,
      CHIBI_SCREEN_W, CHIBI_SCREEN_H);
}

void renderScreen(uint32_t now) {
  drawTimerPanel();
  drawGirl(currentPose, now);
  drawBubble();
}

// ---------- Arduino ----------
void setup() {
  pinMode(PIN_LCD_POWER, OUTPUT);
  digitalWrite(PIN_LCD_POWER, HIGH);

  pinMode(PIN_LCD_BL, OUTPUT);
  digitalWrite(PIN_LCD_BL, HIGH);

  pinMode(PIN_BTN_A, INPUT_PULLUP);
  pinMode(PIN_BTN_B, INPUT_PULLUP);

  Serial.begin(115200);
  randomSeed((uint32_t)micros());

  C_BG = rgb(255, 245, 237);
  C_CARD = rgb(255, 252, 248);
  C_INK = rgb(67, 57, 65);
  C_MUTED = rgb(155, 132, 133);
  C_PINK = rgb(244, 160, 169);
  C_PINK_DARK = rgb(207, 112, 133);
  C_GOLD = rgb(250, 211, 125);
  C_GOLD_DARK = rgb(200, 145, 71);
  C_SKIN = rgb(255, 220, 195);
  C_SKIN_SHADE = rgb(248, 177, 166);
  C_HAIR = rgb(245, 202, 119);
  C_HAIR_DARK = rgb(195, 139, 76);
  C_GREEN = rgb(111, 178, 126);
  C_GREEN_DARK = rgb(52, 115, 82);
  C_CREAM = rgb(255, 239, 191);
  C_WHITE = rgb(255, 255, 255);
  C_MINT = rgb(180, 218, 198);
  C_BLUE = rgb(113, 144, 177);
  C_SHADOW = rgb(229, 198, 187);

  if (!gfx->begin()) {
    Serial.println("Display init failed");
  }
  gfx->setRotation(1); // Landscape: 320 x 170.

  chibiSpritesReady = decodeChibiSpriteData();
  if (!chibiSpritesReady) {
    Serial.println("Chibi sprite decode failed; character will be hidden.");
  } else {
    Serial.println("Chibi sprite sheet loaded.");
  }

  loadConfiguredTime();
  buttonA.lastRaw = buttonA.stable = digitalRead(PIN_BTN_A);
  buttonB.lastRaw = buttonB.stable = digitalRead(PIN_BTN_B);

  say("Privet! Poekhali!", 3000);
  setPose(POSE_WAVE, 2600);
  lastFrameAt = millis();
  Serial.println("Chibi Focus Buddy is ready.");
}

void loop() {
  const uint32_t now = millis();

  pollButton(buttonA, now, onButtonAShort, onButtonALong);
  pollButton(buttonB, now, onButtonBShort, onButtonBLong);

  updateTimer(now);
  updateAnimations(now);

  if ((uint32_t)(now - lastFrameAt) >= 90) {
    lastFrameAt = now;
    renderScreen(now);
  }

  delay(2);
}
