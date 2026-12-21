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

void thickLine(int x1, int y1, int x2, int y2,
               uint16_t color, uint8_t thickness = 4) {
  gfx->drawLine(x1, y1, x2, y2, color);
  for (int8_t i = 1; i < thickness; ++i) {
    gfx->drawLine(x1 + i, y1, x2 + i, y2, color);
    gfx->drawLine(x1, y1 + i, x2, y2 + i, color);
  }
}

void drawGirl(int baseX, int topY, Pose pose, uint32_t now) {
  int bob = (int)(sin((double)now / 270.0) * 2.0);
  int runShift = 0;
  if (pose == POSE_RUN) runShift = (int)(sin((double)now / 180.0) * 22.0);
  const int cx = baseX + runShift;
  const int headY = topY + 28 + bob;
  const int bodyY = topY + 60 + bob;

  // Tiny ground shadow.
  gfx->fillEllipse(cx - 29, 151, 58, 7, C_SHADOW);

  // Hair behind the head.
  gfx->fillRoundRect(cx - 29, headY - 25, 58, 61, 17, C_HAIR_DARK);
  gfx->fillRoundRect(cx - 26, headY - 23, 52, 55, 16, C_HAIR);

  // Arms behind the sweater.
  if (pose == POSE_WAVE || pose == POSE_CHEER || pose == POSE_STRETCH) {
    const int wave = (pose == POSE_WAVE) ? (int)(sin((double)now / 85.0) * 6.0)
                    : (pose == POSE_CHEER) ? (int)(sin((double)now / 115.0) * 3.0) : 0;
    thickLine(cx - 14, bodyY + 8, cx - 31, bodyY - 12, C_SKIN, 6);
    thickLine(cx + 14, bodyY + 8,
              cx + (pose == POSE_STRETCH ? 25 : 31) + wave,
              bodyY - (pose == POSE_STRETCH ? 28 : 12) - wave, C_SKIN, 6);
    gfx->fillCircle(cx - 31, bodyY - 12, 4, C_SKIN);
    gfx->fillCircle(cx + (pose == POSE_STRETCH ? 25 : 31) + wave,
                    bodyY - (pose == POSE_STRETCH ? 28 : 12) - wave, 4, C_SKIN);
  } else if (pose == POSE_STUDY || pose == POSE_LOOK) {
    thickLine(cx - 14, bodyY + 7, cx - 34, bodyY + 20, C_SKIN, 6);
    gfx->fillCircle(cx - 34, bodyY + 20, 4, C_SKIN);
    thickLine(cx + 14, bodyY + 7, cx + 28, bodyY + 20, C_SKIN, 6);
    gfx->fillCircle(cx + 28, bodyY + 20, 4, C_SKIN);
  } else if (pose == POSE_RUN) {
    thickLine(cx - 14, bodyY + 7, cx - 28, bodyY + 19, C_SKIN, 6);
    thickLine(cx + 14, bodyY + 7, cx + 27, bodyY - 1, C_SKIN, 6);
  } else {
    thickLine(cx - 14, bodyY + 7, cx - 27, bodyY + 24, C_SKIN, 6);
    thickLine(cx + 14, bodyY + 7, cx + 27, bodyY + 24, C_SKIN, 6);
  }

  // Legs and little shoes.
  if (pose == POSE_RUN) {
    thickLine(cx - 9, bodyY + 29, cx - 21, bodyY + 45, C_BLUE, 7);
    thickLine(cx + 8, bodyY + 29, cx + 20, bodyY + 43, C_BLUE, 7);
    gfx->fillRoundRect(cx - 28, bodyY + 40, 15, 7, 3, C_PINK_DARK);
    gfx->fillRoundRect(cx + 14, bodyY + 39, 15, 7, 3, C_PINK_DARK);
  } else {
    thickLine(cx - 9, bodyY + 28, cx - 12, bodyY + 43, C_BLUE, 7);
    thickLine(cx + 9, bodyY + 28, cx + 12, bodyY + 43, C_BLUE, 7);
    gfx->fillRoundRect(cx - 21, bodyY + 39, 17, 7, 3, C_PINK_DARK);
    gfx->fillRoundRect(cx + 4, bodyY + 39, 17, 7, 3, C_PINK_DARK);
  }

  // Sweater / dress.
  gfx->fillRoundRect(cx - 19, bodyY - 2, 38, 37, 10, C_MINT);
  gfx->fillRoundRect(cx - 15, bodyY + 3, 30, 27, 8, C_PINK);
  gfx->fillTriangle(cx - 7, bodyY + 1, cx + 7, bodyY + 1,
                    cx, bodyY + 14, C_WHITE);
  gfx->fillCircle(cx, bodyY + 17, 2, C_GOLD_DARK);

  // Face.
  gfx->fillCircle(cx, headY, 25, C_SKIN);
  gfx->fillCircle(cx - 23, headY + 5, 5, C_SKIN_SHADE);
  gfx->fillCircle(cx + 23, headY + 5, 5, C_SKIN_SHADE);

  // Blonde bob and fringe.
  gfx->fillCircle(cx - 17, headY - 18, 12, C_HAIR);
  gfx->fillCircle(cx, headY - 24, 15, C_GOLD);
  gfx->fillCircle(cx + 16, headY - 18, 12, C_HAIR);
  gfx->fillTriangle(cx - 23, headY - 9, cx - 3, headY - 18,
                    cx - 12, headY + 2, C_GOLD);
  gfx->fillTriangle(cx - 8, headY - 15, cx + 10, headY - 18,
                    cx + 2, headY + 1, C_HAIR);
  gfx->fillTriangle(cx + 4, headY - 17, cx + 23, headY - 9,
                    cx + 13, headY + 2, C_GOLD);

  // Green eyes. The occasional blink is a small closed-eye line.
  const bool blink = ((now / 4300UL) % 7UL == 0UL) && ((now % 4300UL) < 150UL);
  if (blink) {
    thickLine(cx - 15, headY + 1, cx - 7, headY + 1, C_HAIR_DARK, 2);
    thickLine(cx + 7, headY + 1, cx + 15, headY + 1, C_HAIR_DARK, 2);
  } else {
    gfx->fillCircle(cx - 11, headY + 1, 5, C_WHITE);
    gfx->fillCircle(cx + 11, headY + 1, 5, C_WHITE);
    gfx->fillCircle(cx - 10, headY + 2, 3, C_GREEN);
    gfx->fillCircle(cx + 10, headY + 2, 3, C_GREEN);
    gfx->fillCircle(cx - 10, headY + 2, 1, C_INK);
    gfx->fillCircle(cx + 10, headY + 2, 1, C_INK);
  }

  // Rosy cheeks and smile.
  gfx->fillCircle(cx - 17, headY + 11, 3, C_PINK_DARK);
  gfx->fillCircle(cx + 17, headY + 11, 3, C_PINK_DARK);
  gfx->drawLine(cx - 4, headY + 14, cx, headY + 16, C_PINK_DARK);
  gfx->drawLine(cx, headY + 16, cx + 4, headY + 14, C_PINK_DARK);

  // Hair shine and a small star clip.
  gfx->drawLine(cx - 17, headY - 20, cx - 10, headY - 24, C_CREAM);
  gfx->fillCircle(cx + 23, headY - 15, 3, C_GREEN);

  // Tablet on the desk while she draws.
  if (pose == POSE_STUDY || pose == POSE_LOOK) {
    gfx->fillRoundRect(cx - 57, 134, 83, 8, 3, C_GOLD_DARK);
    gfx->fillRoundRect(cx - 53, 128, 74, 8, 2, C_BLUE);
    gfx->drawLine(cx - 37, 131, cx - 21, 131, C_MINT);
    gfx->drawLine(cx - 15, 131, cx - 3, 131, C_PINK);
    gfx->drawLine(cx + 2, 131, cx + 12, 131, C_MINT);
    // Stylus moves a little while she sketches.
    const int penMove = (int)(sin((double)now / 145.0) * 3.0);
    gfx->drawLine(cx - 33 + penMove, bodyY + 20,
                  cx - 23 + penMove, bodyY + 8, C_INK);
  }

  // Resting mug and sparkle.
  if (pose == POSE_REST) {
    gfx->fillRoundRect(cx + 27, 129, 12, 13, 3, C_WHITE);
    gfx->drawLine(cx + 39, 132, cx + 44, 132, C_WHITE);
    gfx->drawLine(cx + 44, 132, cx + 44, 139, C_WHITE);
    gfx->drawLine(cx + 44, 139, cx + 39, 139, C_WHITE);
  }

  if (pose == POSE_WAVE || pose == POSE_CHEER) {
    gfx->drawLine(cx + 37, headY - 22, cx + 42, headY - 29, C_GOLD);
    gfx->drawLine(cx + 42, headY - 29, cx + 47, headY - 22, C_GOLD);
  }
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
