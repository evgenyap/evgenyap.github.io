#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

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

  gfx->fillRoundRect(174, 5, 140, 27, 7, C_WHITE);
  gfx->drawRoundRect(174, 5, 140, 27, 7, C_PINK);
  gfx->fillTriangle(222, 31, 232, 31, 226, 38, C_WHITE);

  gfx->setTextSize(1);
  gfx->setTextColor(C_INK, C_WHITE);
  gfx->setCursor(182, 15);
  gfx->print(speech);
}

void drawTimerPanel() {
  gfx->fillScreen(C_BG);

  // Soft background accents.
  gfx->fillCircle(302, 151, 34, rgb(255, 232, 218));
  gfx->fillCircle(185, 112, 11, rgb(255, 226, 221));
  gfx->drawFastHLine(8, 22, 304, rgb(244, 211, 199));

  gfx->fillRoundRect(8, 30, 157, 130, 10, C_CARD);
  gfx->drawRoundRect(8, 30, 157, 130, 10, rgb(242, 211, 198));

  gfx->setTextSize(1);
  gfx->setTextColor(C_PINK_DARK, C_CARD);
  gfx->setCursor(17, 40);
  gfx->print("LITTLE FOCUS CLUB");

  gfx->setTextColor(C_MUTED, C_CARD);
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
  gfx->setTextColor(C_INK, C_CARD);
  gfx->setCursor(16, 75);
  gfx->print(timerText);

  gfx->setTextSize(1);
  gfx->setTextColor(C_MUTED, C_CARD);
  gfx->setCursor(17, 111);

  if (celebrating) gfx->print("YOU DID AMAZING!");
  else if (timerState == TIMER_RUNNING && pomodoroBreak) gfx->print("REST AND RECHARGE");
  else if (timerState == TIMER_RUNNING) gfx->print("YOU ARE IN THE ZONE");
  else if (timerState == TIMER_PAUSED) gfx->print("PAUSED - TAKE A BREATH");
  else gfx->print("READY WHEN YOU ARE");

  // Progress bar.
  gfx->drawRoundRect(17, 126, 138, 8, 4, rgb(231, 211, 204));
  float progress = 0.0f;
  if (segmentSeconds > 0) {
    progress = 1.0f - ((float)remainingSeconds / (float)segmentSeconds);
  }
  if (progress < 0.0f) progress = 0.0f;
  if (progress > 1.0f) progress = 1.0f;
  const int barWidth = (int)(134.0f * progress);
  if (barWidth > 0) gfx->fillRoundRect(19, 128, barWidth, 4, 2, C_PINK);

  gfx->setTextColor(C_MUTED, C_CARD);
  gfx->setCursor(17, 143);
  gfx->print("A: +5m  hold A: mode");
  gfx->setCursor(17, 153);
  gfx->print("B: start/pause  hold: stop");
}

// Pixel-art character renderer. The source canvas is 48x64 pixels;
// each art pixel is expanded to a crisp 2x2 block for the 320x170 LCD.
static constexpr uint16_t CHIBI_TRANSPARENT = 0xF81F;
static uint16_t chibiCanvas[96 * 128];

void chibiPixel(int x, int y, uint16_t color) {
  if (x < 0 || x >= 48 || y < 0 || y >= 64) return;
  const int xx = x * 2;
  const int yy = y * 2;
  chibiCanvas[yy * 96 + xx] = color;
  chibiCanvas[yy * 96 + xx + 1] = color;
  chibiCanvas[(yy + 1) * 96 + xx] = color;
  chibiCanvas[(yy + 1) * 96 + xx + 1] = color;
}

void chibiRect(int x, int y, int w, int h, uint16_t color) {
  for (int yy = y; yy < y + h; ++yy)
    for (int xx = x; xx < x + w; ++xx)
      chibiPixel(xx, yy, color);
}

void chibiLine(int x0, int y0, int x1, int y1, uint16_t color) {
  const int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  const int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  while (true) {
    chibiPixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void drawGirl(int baseX, int topY, Pose pose, uint32_t now) {
  const uint16_t O = rgb(28, 17, 26);
  const uint16_t O2 = rgb(53, 30, 43);
  const uint16_t HD = rgb(119, 76, 57);
  const uint16_t HS = rgb(169, 117, 67);
  const uint16_t H = rgb(222, 177, 105);
  const uint16_t HL = rgb(250, 220, 151);
  const uint16_t HG = rgb(255, 244, 208);
  const uint16_t SK = rgb(255, 222, 207);
  const uint16_t SKS = rgb(238, 151, 145);
  const uint16_t BL = rgb(246, 119, 143);
  const uint16_t ED = rgb(41, 22, 32);
  const uint16_t EG = rgb(83, 163, 111);
  const uint16_t EGD = rgb(39, 93, 66);
  const uint16_t EW = rgb(255, 250, 242);
  const uint16_t RD = rgb(49, 21, 37);
  const uint16_t R = rgb(105, 37, 58);
  const uint16_t RL = rgb(162, 62, 78);
  const uint16_t SH = rgb(255, 244, 231);
  const uint16_t SHD = rgb(173, 190, 207);
  const uint16_t SHOE = rgb(45, 30, 44);
  const uint16_t TABLET = rgb(57, 49, 68);
  const uint16_t TABLETL = rgb(146, 171, 192);
  const uint16_t MUG = rgb(255, 244, 230);
  const uint16_t STEAM = rgb(236, 188, 190);
  const uint16_t SPARK = rgb(255, 222, 139);

  const int screenX = baseX - 48;
  const int screenY = topY - 5;
  const int bob = (int)(sin((double)now / 270.0) * 1.0);
  const int run = (pose == POSE_RUN) ? (int)(sin((double)now / 180.0) * 3.0) : 0;
  const int wave = (pose == POSE_WAVE) ? (int)(sin((double)now / 85.0) * 2.0) : 0;

  // Clear the transparent canvas.
  for (int i = 0; i < 96 * 128; ++i) chibiCanvas[i] = CHIBI_TRANSPARENT;

  // Ground shadow and back silhouette of the blonde bob.
  if (pose != POSE_STUDY && pose != POSE_LOOK && pose != POSE_REST)
    chibiRect(11 + run, 60, 27, 2, rgb(87, 60, 67));

  chibiRect(18 + run, 4 + bob, 12, 3, O);
  chibiRect(13 + run, 7 + bob, 22, 4, O);
  chibiRect(10 + run, 11 + bob, 28, 5, O);
  chibiRect(8 + run, 16 + bob, 32, 19, O);
  chibiRect(9 + run, 34 + bob, 30, 9, O);
  chibiRect(13 + run, 41 + bob, 22, 6, O);

  chibiRect(19 + run, 5 + bob, 10, 2, HS);
  chibiRect(14 + run, 8 + bob, 20, 3, HS);
  chibiRect(11 + run, 12 + bob, 26, 4, H);
  chibiRect(9 + run, 17 + bob, 30, 17, H);
  chibiRect(10 + run, 34 + bob, 28, 8, HS);
  chibiRect(14 + run, 41 + bob, 20, 4, HD);

  // Pixel clusters and bright strands in the crown.
  chibiRect(17 + run, 8 + bob, 5, 2, HL);
  chibiRect(21 + run, 6 + bob, 5, 2, HG);
  chibiRect(27 + run, 8 + bob, 4, 2, HL);
  chibiRect(14 + run, 12 + bob, 3, 3, H);
  chibiRect(31 + run, 13 + bob, 4, 2, HG);
  chibiRect(10 + run, 24 + bob, 2, 8, HD);
  chibiRect(37 + run, 23 + bob, 2, 9, HD);
  chibiLine(13 + run, 18 + bob, 11 + run, 28 + bob, O2);
  chibiLine(36 + run, 18 + bob, 39 + run, 29 + bob, O2);

  // Tiny neck and dark burgundy outfit with white collar.
  chibiRect(21 + run, 37 + bob, 6, 6, O);
  chibiRect(22 + run, 38 + bob, 4, 5, SK);
  chibiRect(14 + run, 42 + bob, 20, 15, O);
  chibiRect(15 + run, 43 + bob, 18, 12, R);
  chibiRect(18 + run, 46 + bob, 12, 9, RD);
  chibiRect(20 + run, 49 + bob, 8, 8, R);
  chibiRect(21 + run, 51 + bob, 2, 3, RL);
  chibiRect(25 + run, 51 + bob, 2, 3, RL);
  chibiRect(20 + run, 57, 4, 4, SHOE);
  chibiRect(25 + run, 57, 4, 4, SHOE);
  chibiRect(18 + run, 60, 6, 2, O);
  chibiRect(24 + run, 60, 6, 2, O);
  chibiRect(20 + run, 40 + bob, 8, 2, SH);
  chibiLine(20 + run, 40 + bob, 24 + run, 45 + bob, O2);
  chibiLine(28 + run, 40 + bob, 24 + run, 45 + bob, O2);
  chibiRect(22 + run, 45 + bob, 4, 4, SH);
  chibiRect(23 + run, 47 + bob, 2, 4, rgb(79, 45, 70));

  // Arms are different silhouettes for each action.
  if (pose == POSE_WAVE) {
    chibiLine(17 + run, 45 + bob, 13 + run, 50 + bob, O);
    chibiLine(17 + run, 45 + bob, 13 + run, 50 + bob, R);
    chibiLine(31 + run, 44 + bob, 36 + run, 35 + bob, O);
    chibiLine(36 + run, 35 + bob, 39 + run, 23 + bob - wave, O);
    chibiLine(31 + run, 44 + bob, 36 + run, 35 + bob, RL);
    chibiLine(36 + run, 35 + bob, 39 + run, 23 + bob - wave, RL);
    chibiRect(37 + run, 19 + bob - wave, 6, 7, SK);
    chibiRect(38 + run, 18 + bob - wave, 3, 2, SK);
    chibiRect(40 + run, 22 + bob - wave, 1, 2, HG);
  } else if (pose == POSE_CHEER) {
    chibiLine(17 + run, 44 + bob, 11 + run, 32 + bob, O);
    chibiLine(17 + run, 44 + bob, 11 + run, 32 + bob, R);
    chibiLine(31 + run, 44 + bob, 37 + run, 32 + bob, O);
    chibiLine(31 + run, 44 + bob, 37 + run, 32 + bob, RL);
    chibiRect(8 + run, 28 + bob, 6, 6, SK);
    chibiRect(34 + run, 28 + bob, 6, 6, SK);
  } else if (pose == POSE_STRETCH) {
    chibiLine(18 + run, 44 + bob, 14 + run, 29 + bob, O);
    chibiLine(18 + run, 44 + bob, 14 + run, 29 + bob, R);
    chibiLine(30 + run, 44 + bob, 34 + run, 29 + bob, O);
    chibiLine(30 + run, 44 + bob, 34 + run, 29 + bob, RL);
    chibiRect(11 + run, 25 + bob, 6, 6, SK);
    chibiRect(31 + run, 25 + bob, 6, 6, SK);
  } else if (pose == POSE_STUDY || pose == POSE_LOOK) {
    chibiLine(17 + run, 45 + bob, 19 + run, 52 + bob, O);
    chibiLine(17 + run, 45 + bob, 19 + run, 52 + bob, R);
    chibiLine(31 + run, 45 + bob, 29 + run, 52 + bob, O);
    chibiLine(31 + run, 45 + bob, 29 + run, 52 + bob, RL);
    chibiRect(18 + run, 50 + bob, 4, 4, SK);
    chibiRect(27 + run, 50 + bob, 4, 4, SK);
  } else if (pose == POSE_RUN) {
    chibiLine(17 + run, 45 + bob, 10 + run, 49 + bob, O);
    chibiLine(17 + run, 45 + bob, 10 + run, 49 + bob, RL);
    chibiLine(31 + run, 44 + bob, 38 + run, 40 + bob, O);
    chibiLine(31 + run, 44 + bob, 38 + run, 40 + bob, R);
    chibiLine(20 + run, 56, 13 + run, 60, O);
    chibiLine(20 + run, 56, 13 + run, 60, SHOE);
    chibiLine(27 + run, 56, 35 + run, 59, O);
    chibiLine(27 + run, 56, 35 + run, 59, SHOE);
  } else {
    chibiLine(17 + run, 45 + bob, 13 + run, 52 + bob, O);
    chibiLine(17 + run, 45 + bob, 13 + run, 52 + bob, R);
    chibiLine(31 + run, 45 + bob, 35 + run, 52 + bob, O);
    chibiLine(31 + run, 45 + bob, 35 + run, 52 + bob, R);
  }

  // Face outline and soft skin shading.
  chibiRect(13 + run, 13 + bob, 22, 26, O);
  chibiRect(14 + run, 14 + bob, 20, 24, SK);
  chibiRect(15 + run, 15 + bob, 18, 22, SK);
  chibiRect(14 + run, 31 + bob, 20, 5, SKS);
  chibiRect(17 + run, 35 + bob, 14, 4, SK);
  chibiRect(14 + run, 31 + bob, 4, 3, BL);
  chibiRect(30 + run, 31 + bob, 4, 3, BL);
  chibiRect(17 + run, 17 + bob, 4, 2, rgb(255, 239, 227));

  // Oversized anime eyes with green irises and hard pixel highlights.
  if (pose == POSE_IDLE && (now % 5500UL) < 150UL) {
    chibiLine(15 + run, 27 + bob, 21 + run, 27 + bob, ED);
    chibiLine(27 + run, 27 + bob, 33 + run, 27 + bob, ED);
  } else {
    chibiRect(14 + run, 23 + bob, 9, 12, ED);
    chibiRect(27 + run, 23 + bob, 9, 12, ED);
    chibiRect(15 + run, 24 + bob, 7, 9, EW);
    chibiRect(28 + run, 24 + bob, 7, 9, EW);
    chibiRect(17 + run, 26 + bob, 5, 8, EGD);
    chibiRect(29 + run, 26 + bob, 5, 8, EGD);
    chibiRect(18 + run, 27 + bob, 4, 6, EG);
    chibiRect(30 + run, 27 + bob, 4, 6, EG);
    chibiRect(18 + run, 31 + bob, 3, 2, rgb(160, 215, 147));
    chibiRect(30 + run, 31 + bob, 3, 2, rgb(160, 215, 147));
    chibiRect(16 + run, 24 + bob, 2, 3, EW);
    chibiRect(29 + run, 24 + bob, 2, 3, EW);
    chibiLine(14 + run, 23 + bob, 18 + run, 21 + bob, O);
    chibiLine(18 + run, 21 + bob, 22 + run, 23 + bob, O);
    chibiLine(27 + run, 23 + bob, 31 + run, 21 + bob, O);
    chibiLine(31 + run, 21 + bob, 35 + run, 23 + bob, O);
  }

  // Tiny mouth and pixel blush.
  chibiRect(13 + run, 32 + bob, 3, 2, BL);
  chibiRect(32 + run, 32 + bob, 3, 2, BL);
  chibiPixel(23 + run, 36 + bob, O2);
  chibiPixel(24 + run, 37 + bob, O2);
  chibiPixel(25 + run, 36 + bob, O2);

  // Blonde bangs and framing side locks layered over the face.
  chibiRect(11 + run, 14 + bob, 4, 18, H);
  chibiRect(33 + run, 14 + bob, 4, 18, H);
  chibiRect(15 + run, 10 + bob, 7, 8, HS);
  chibiRect(21 + run, 8 + bob, 8, 8, HL);
  chibiRect(28 + run, 10 + bob, 7, 8, H);
  chibiRect(15 + run, 16 + bob, 5, 7, H);
  chibiRect(20 + run, 15 + bob, 5, 8, HL);
  chibiRect(25 + run, 15 + bob, 5, 8, H);
  chibiRect(30 + run, 16 + bob, 4, 7, HS);
  chibiPixel(22 + run, 9 + bob, HG);
  chibiRect(24 + run, 8 + bob, 3, 2, HG);
  chibiRect(29 + run, 11 + bob, 3, 2, HG);
  chibiLine(12 + run, 25 + bob, 11 + run, 36 + bob, O2);
  chibiLine(36 + run, 25 + bob, 37 + run, 36 + bob, O2);
  chibiRect(33 + run, 13 + bob, 4, 2, O);
  chibiRect(34 + run, 12 + bob, 2, 3, RL);
  chibiPixel(35 + run, 12 + bob, EW);

  // Tablet, stylus and desk while she draws.
  if (pose == POSE_STUDY || pose == POSE_LOOK) {
    chibiRect(2, 53, 44, 10, O);
    chibiRect(4, 54, 40, 6, TABLET);
    chibiRect(6, 55, 36, 4, TABLETL);
    chibiLine(10, 57, 17, 56, R);
    chibiLine(20, 57, 28, 56, R);
    chibiLine(31, 56, 38, 58, R);
    const int pen = (int)(sin((double)now / 145.0) * 2.0);
    chibiLine(33 + pen, 50, 29 + pen, 44, O);
    chibiLine(32 + pen, 49, 29 + pen, 44, HG);
  }

  // Mug and steam on a break.
  if (pose == POSE_REST) {
    chibiRect(37, 49, 7, 9, O);
    chibiRect(38, 50, 5, 7, MUG);
    chibiLine(43, 51, 46, 51, MUG);
    chibiLine(46, 51, 46, 56, MUG);
    chibiLine(39, 47, 38, 44, STEAM);
    chibiLine(42, 47, 43, 44, STEAM);
  }

  // Sparkles around the waving / celebrating girl.
  if (pose == POSE_WAVE || pose == POSE_CHEER || pose == POSE_STRETCH) {
    chibiLine(42, 14, 44, 10, SPARK);
    chibiLine(44, 10, 46, 14, SPARK);
    chibiPixel(6, 18, SPARK);
  }

  gfx->draw16bitRGBBitmapWithTranColor(
      screenX, screenY, chibiCanvas, CHIBI_TRANSPARENT, 96, 128);
}

void renderScreen(uint32_t now) {
  drawTimerPanel();

  gfx->setTextSize(1);
  gfx->setTextColor(C_INK, C_BG);
  gfx->setCursor(11, 8);
  gfx->print("FOCUS BUDDY");

  drawGirl(253, 39, currentPose, now);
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
