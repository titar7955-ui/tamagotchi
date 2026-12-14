#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <esp_system.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_SDA 41
#define OLED_SCL 42

// Пины звука и усилителя на плате XH-S3E-AI_V1.0
#define SPK_PIN 7
#define AMP_CTRL_PIN1 46
#define AMP_CTRL_PIN2 18

// Кнопки на плате XH-S3E-AI_V1.0
#define BTN_FEED 39   // Нижняя правая (Vol-) : Покормить
#define BTN_LOVE 40   // Верхняя правая (Vol+) : Погладить
#define BTN_NOTE 0    // Верхняя левая (BOOT)  : Короткое - записка | Долгое (1.5с) - Вкл/Выкл

// Таймеры режимов (в миллисекундах)
#define LONG_PRESS_MS   1500
#define NOTE_SHOW_MS    4000
#define NIGHT_CAT_MS    15100  // Анимация лёгкой дрёмы через 20 секунд бодрствования
#define AUTO_SLEEP_MS   20000  // Автосон через 25 секунд
#define IDLE_HEART_MS   5000   // Взлетающее сердечко каждые 5 секунд
#define COMBO_WINDOW_MS 180    // Окно времени (мс) для одновременного нажатия двух кнопок
#define SPLASH_SHOW_MS  3200   // Время показа приветствия (3.2 сек)

// Фоновый тик раз в 15 минут (900 сек), списание 2% каждые 4 часа суммарного сна (14400 сек)
#define WAKE_TICK_SEC      900ULL
#define DECAY_PERIOD_SEC   14400UL
#define DECAY_AMOUNT       2

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Preferences prefs;

int hunger = 85;
int love = 85;
bool isAway = false;

unsigned long lastDecay = 0;
unsigned long animTimer = 0;
unsigned long actionTimer = 0;
unsigned long noteTimer = 0;
unsigned long lastActivity = 0;
unsigned long idleHeartTimer = 0;
int frame = 0;

String actionText = "";
bool showHearts = false;
bool showKissHearts = false;
bool showNote = false;
int currentNote = 0;

const char* loveNotes[] = {
  "Я тебя люблю! <3",
  "Я скучаю по тебе",
  "Ты моя радость =*",
  "Ты самая красивая",
  "Обнимаю,\nкрепко-крепко",
  "Думаю о тебе <3",
  "Ты моё счастье! ^^",
  "Безумно люблю тебя",
  "Целую твой\nпрекрасный нос =*",
  "Моя прекрасная\nЛёличка"
};
const int notesCount = 10;

// Спрайт 1: бодрствующий котёнок
const unsigned char PROGMEM cat_idle1[] = {
  0x20, 0x04, 0x50, 0x0a, 0x88, 0x11, 0x8f, 0xf1,
  0x80, 0x01, 0x80, 0x01, 0x98, 0x19, 0x98, 0x19,
  0x80, 0x01, 0x81, 0x81, 0x42, 0x42, 0x3c, 0x3c,
  0x18, 0x18, 0x24, 0x24, 0x24, 0x24, 0x18, 0x18
};

// Спрайт 2: котёнок с закрытыми глазками
const unsigned char PROGMEM cat_idle2[] = {
  0x20, 0x04, 0x50, 0x0a, 0x88, 0x11, 0x8f, 0xf1,
  0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x9c, 0x39,
  0x80, 0x01, 0x81, 0x81, 0x42, 0x42, 0x3c, 0x3c,
  0x18, 0x18, 0x24, 0x24, 0x24, 0x24, 0x18, 0x18
};

// Фаза сворачивания 1: присел, опустил голову
const unsigned char PROGMEM cat_curl1[] = {
  0x00, 0x00, 0x00, 0x00, 0x20, 0x04, 0x50, 0x0a,
  0x88, 0x11, 0x8f, 0xf1, 0x80, 0x01, 0x9c, 0x39,
  0x80, 0x01, 0x42, 0x42, 0x3c, 0x3c, 0x3c, 0x3c,
  0x42, 0x42, 0x7e, 0x7e, 0x00, 0x00, 0x00, 0x00
};

// Фаза сворачивания 2: полуклубочек (укладывается на бок)
const unsigned char PROGMEM cat_curl2[] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x20,
  0x14, 0x50, 0x22, 0x88, 0x23, 0xf8, 0x40, 0x04,
  0x4c, 0x64, 0x40, 0x04, 0x40, 0x14, 0x20, 0x28,
  0x1f, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

// Фаза сворачивания 3: полный клубочек с хвостиком
const unsigned char PROGMEM cat_sleep[] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x06, 0x18, 0x09, 0x24, 0x10, 0xc2,
  0x20, 0x01, 0x46, 0x31, 0x40, 0x01, 0x40, 0x09,
  0x20, 0x12, 0x1f, 0xfc, 0x00, 0x00, 0x00, 0x00
};

const unsigned char PROGMEM heart_bmp[] = {
  0x00, 0x66, 0xff, 0xff, 0x7e, 0x3c, 0x18, 0x00
};

const unsigned char PROGMEM big_heart_bmp[] = {
  0x00, 0x00, 0x3c, 0x3c, 0x7e, 0x7e, 0xff, 0xff,
  0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0xfe,
  0x3f, 0xfc, 0x1f, 0xf8, 0x0f, 0xf0, 0x07, 0xe0,
  0x03, 0xc0, 0x01, 0x80, 0x00, 0x00, 0x00, 0x00
};

const uint8_t PROGMEM rusFont5x7[][5] = {
  {0x7E,0x11,0x11,0x11,0x7E}, // А (0)
  {0x7F,0x49,0x49,0x49,0x33}, // Б (1)
  {0x7F,0x49,0x49,0x49,0x36}, // В (2)
  {0x7F,0x01,0x01,0x01,0x03}, // Г (3)
  {0x60,0x3E,0x21,0x3F,0x60}, // Д (4)
  {0x7F,0x49,0x49,0x49,0x41}, // Е (5)
  {0x77,0x08,0x7F,0x08,0x77}, // Ж (6)
  {0x41,0x49,0x49,0x49,0x36}, // З (7)
  {0x7F,0x10,0x08,0x04,0x7F}, // И (8)
  {0x7C,0x12,0x09,0x06,0x7C}, // Й (9)
  {0x7F,0x08,0x14,0x22,0x41}, // К (10)
  {0x40,0x3E,0x01,0x01,0x7F}, // Л (11)
  {0x7F,0x02,0x0C,0x02,0x7F}, // М (12)
  {0x7F,0x08,0x08,0x08,0x7F}, // Н (13)
  {0x3E,0x41,0x41,0x41,0x3E}, // О (14)
  {0x7F,0x01,0x01,0x01,0x7F}, // П (15)
  {0x7F,0x09,0x09,0x09,0x06}, // Р (16)
  {0x3E,0x41,0x41,0x41,0x22}, // С (17)
  {0x01,0x01,0x7F,0x01,0x01}, // Т (18)
  {0x27,0x48,0x48,0x48,0x3F}, // У (19)
  {0x0E,0x11,0x7F,0x11,0x0E}, // Ф (20)
  {0x63,0x14,0x08,0x14,0x63}, // Х (21)
  {0x3F,0x20,0x20,0x3F,0x60}, // Ц (22)
  {0x07,0x08,0x08,0x08,0x7F}, // Ч (23)
  {0x7F,0x40,0x7F,0x40,0x7F}, // Ш (24)
  {0x3F,0x20,0x3F,0x20,0x7F}, // Щ (25)
  {0x01,0x7F,0x48,0x48,0x30}, // Ъ (26)
  {0x7F,0x48,0x30,0x00,0x7F}, // Ы (27)
  {0x00,0x7F,0x48,0x48,0x30}, // Ь (28)
  {0x22,0x41,0x49,0x49,0x3E}, // Э (29)
  {0x7F,0x08,0x3E,0x41,0x3E}, // Ю (30)
  {0x46,0x29,0x19,0x09,0x7F}, // Я (31)
  {0x20,0x54,0x54,0x54,0x78}, // а (32)
  {0x3C,0x4A,0x4A,0x49,0x31}, // б (33)
  {0x7C,0x54,0x54,0x28,0x00}, // в (34)
  {0x7C,0x04,0x04,0x04,0x0C}, // г (35)
  {0x60,0x38,0x24,0x3C,0x60}, // д (36)
  {0x38,0x54,0x54,0x54,0x18}, // е (37)
  {0x6C,0x10,0x7C,0x10,0x6C}, // ж (38)
  {0x44,0x44,0x54,0x54,0x28}, // з (39)
  {0x7C,0x20,0x10,0x08,0x7C}, // и (40)
  {0x7C,0x22,0x11,0x0A,0x7C}, // й (41)
  {0x7C,0x10,0x28,0x44,0x00}, // к (42)
  {0x40,0x38,0x04,0x04,0x7C}, // л (43)
  {0x7C,0x08,0x10,0x08,0x7C}, // м (44)
  {0x7C,0x10,0x10,0x10,0x7C}, // н (45)
  {0x38,0x44,0x44,0x44,0x38}, // о (46)
  {0x7C,0x04,0x04,0x04,0x7C}, // п (47)
  {0x7C,0x14,0x14,0x14,0x08}, // р (48)
  {0x38,0x44,0x44,0x44,0x20}, // с (49)
  {0x04,0x04,0x3C,0x04,0x04}, // т (50)
  {0x0C,0x50,0x50,0x50,0x3C}, // у (51)
  {0x18,0x24,0x7E,0x24,0x18}, // ф (52)
  {0x44,0x28,0x10,0x28,0x44}, // х (53)
  {0x3C,0x20,0x20,0x3C,0x60}, // ц (54)
  {0x0C,0x10,0x10,0x10,0x7C}, // ч (55)
  {0x7C,0x40,0x7C,0x40,0x7C}, // ш (56)
  {0x3C,0x20,0x3C,0x20,0x7C}, // щ (57)
  {0x04,0x7C,0x50,0x50,0x20}, // ъ (58)
  {0x7C,0x50,0x20,0x00,0x7C}, // ы (59)
  {0x00,0x7C,0x50,0x50,0x20}, // ь (60)
  {0x28,0x44,0x54,0x54,0x38}, // э (61)
  {0x7C,0x10,0x38,0x44,0x38}, // ю (62)
  {0x48,0x54,0x34,0x14,0x7C}, // я (63)
  {0x7F,0x49,0x49,0x49,0x41}, // Ё (64)
  {0x38,0x55,0x54,0x55,0x18}  // ё (65)
};
bool isButtonPressed(uint8_t pin) {
  if (digitalRead(pin) != LOW) return false;
  delay(20);
  return (digitalRead(pin) == LOW);
}

void disableAmp() {
  pinMode(SPK_PIN, INPUT);
  pinMode(AMP_CTRL_PIN1, OUTPUT);
  digitalWrite(AMP_CTRL_PIN1, LOW);
  pinMode(AMP_CTRL_PIN2, OUTPUT);
  digitalWrite(AMP_CTRL_PIN2, LOW);
}

void enableAmp() {
  pinMode(AMP_CTRL_PIN1, OUTPUT);
  digitalWrite(AMP_CTRL_PIN1, HIGH);
  pinMode(AMP_CTRL_PIN2, OUTPUT);
  digitalWrite(AMP_CTRL_PIN2, HIGH);
  delay(15); // Стабилизация усилителя перед подачей тона
}

void playToneRaw(int freq, int durationMs) {
  if (freq > 0) {
    ledcAttach(SPK_PIN, freq, 10);
    ledcWrite(SPK_PIN, 3);
    delay(durationMs);
    ledcWrite(SPK_PIN, 0);
    ledcDetach(SPK_PIN);
  } else {
    delay(durationMs);
  }
  delay(10);
}

void soundStart() {
  enableAmp();
  playToneRaw(523, 80);
  playToneRaw(659, 80);
  playToneRaw(784, 140);
  disableAmp();
}

void soundPowerOff() {
  enableAmp();
  playToneRaw(784, 90);
  playToneRaw(659, 90);
  playToneRaw(523, 150);
  disableAmp();
}

void soundFeed() {
  enableAmp();
  playToneRaw(587, 80);
  playToneRaw(880, 130);
  disableAmp();
}

void soundLove() {
  enableAmp();
  playToneRaw(523, 75);
  playToneRaw(659, 75);
  playToneRaw(784, 75);
  playToneRaw(1046, 150);
  disableAmp();
}

void soundKiss() {
  enableAmp();
  playToneRaw(659, 65);
  playToneRaw(880, 65);
  playToneRaw(1175, 85);
  playToneRaw(1046, 85);
  playToneRaw(1318, 200);
  disableAmp();
}

void soundNoteOpen() {
  enableAmp();
  playToneRaw(659, 75);
  playToneRaw(784, 75);
  playToneRaw(988, 140);
  disableAmp();
}

void soundNoteClose() {
  enableAmp();
  playToneRaw(784, 65);
  playToneRaw(523, 95);
  disableAmp();
}

void soundSad() {
  enableAmp();
  playToneRaw(440, 150);
  playToneRaw(392, 150);
  playToneRaw(349, 250);
  disableAmp();
}

int utf8Length(const char* str) {
  int count = 0;
  for (int i = 0; str[i] != '\0'; i++) {
    if ((str[i] & 0xC0) != 0x80) count++;
  }
  return count;
}

void printRus(int x, int y, const char* str) {
  int curX = x;
  int i = 0;
  while (str[i] != '\0') {
    uint8_t c = (uint8_t)str[i];
    if (c < 0x80) {
      display.drawChar(curX, y, c, SSD1306_WHITE, SSD1306_BLACK, 1);
      curX += 6;
      i++;
    } else if ((c == 0xD0 || c == 0xD1) && str[i + 1] != '\0') {
      uint8_t c2 = (uint8_t)str[i + 1];
      int idx = -1;
      if (c == 0xD0) {
        if (c2 == 0x81) idx = 64;
        else if (c2 >= 0x90 && c2 <= 0xBF) idx = c2 - 0x90;
      } else if (c == 0xD1) {
        if (c2 == 0x91) idx = 65;
        else if (c2 >= 0x80 && c2 <= 0x8F) idx = 48 + (c2 - 0x80);
      }
      if (idx >= 0) {
        for (int col = 0; col < 5; col++) {
          uint8_t line = pgm_read_byte(&rusFont5x7[idx][col]);
          for (int row = 0; row < 7; row++) {
            if (line & (1 << row)) {
              display.drawPixel(curX + col, y + row, SSD1306_WHITE);
            }
          }
        }
      }
      curX += 6;
      i += 2;
    } else {
      i++;
    }
  }
}

void printRusCentered(int y, const char* str) {
  int x = max(0, (SCREEN_WIDTH - utf8Length(str) * 6) / 2);
  printRus(x, y, str);
}

void drawSprite16x16(const unsigned char* sprite, int posX, int posY) {
  for (int y = 0; y < 16; y++) {
    for (int x = 0; x < 16; x++) {
      uint8_t byteVal = pgm_read_byte(&sprite[y * 2 + (x / 8)]);
      if (byteVal & (0x80 >> (x % 8))) {
        display.fillRect(posX + x * 2, posY + y * 2, 2, 2, SSD1306_WHITE);
      }
    }
  }
}

void drawScaledHeart(int scale, int startY) {
  int size = 16 * scale;
  int startX = (SCREEN_WIDTH - size) / 2;
  for (int y = 0; y < 16; y++) {
    for (int x = 0; x < 16; x++) {
      uint8_t byteVal = pgm_read_byte(&big_heart_bmp[y * 2 + (x / 8)]);
      if (byteVal & (0x80 >> (x % 8))) {
        display.fillRect(startX + x * scale, startY + y * scale, scale, scale, SSD1306_WHITE);
      }
    }
  }
}

void saveState() {
  prefs.putInt("hunger", hunger);
  prefs.putInt("love", love);
  prefs.putBool("away", isAway);
}

void startDeepSleepPins(bool enableTimer) {
  unsigned long waitStart = millis();
  while (digitalRead(BTN_NOTE) == LOW && (millis() - waitStart < 3000)) {
    delay(20);
  }
  delay(80);
  rtc_gpio_pullup_en(GPIO_NUM_0);
  rtc_gpio_pulldown_dis(GPIO_NUM_0);
  esp_sleep_enable_ext1_wakeup(1ULL << GPIO_NUM_0, (esp_sleep_ext1_wakeup_mode_t)0);
  if (enableTimer && !isAway) {
    esp_sleep_enable_timer_wakeup(WAKE_TICK_SEC * 1000000ULL);
  }
  esp_deep_sleep_start();
}

void goSleepHardware(bool enableTimer) {
  disableAmp();
  display.clearDisplay();
  display.display();
  display.ssd1306_command(SSD1306_DISPLAYOFF);
  delay(30);
  startDeepSleepPins(enableTimer);
}

void enterDeepSleep(bool autoSleep) {
  saveState();
  prefs.putBool("manualOff", !autoSleep);
  prefs.end();

  if (autoSleep) {
    const unsigned char* curlFrames[] = { cat_idle2, cat_curl1, cat_curl2 };
    for (int i = 0; i < 3; i++) {
      display.clearDisplay();
      drawSprite16x16(curlFrames[i], 48, 12 + i * 2);
      printRusCentered(48, "Спокойного сна =*");
      display.display();
      delay(320);
    }

    soundPowerOff();
    for (int step = 0; step < 6; step++) {
      display.clearDisplay();
      drawSprite16x16(cat_sleep, 44, 14);

      int zShift = (step % 2) * 2;
      display.setTextSize(1);
      display.setCursor(78, 24 - zShift);
      display.print("z");
      display.setCursor(86, 18 + zShift);
      display.print("Z");
      display.setCursor(94, 12 - zShift);
      display.print("z");

      printRusCentered(48, "Спокойного сна =*");
      display.display();
      delay(300);
    }
  } else {
    display.clearDisplay();
    display.drawBitmap(60, 10, heart_bmp, 8, 8, SSD1306_WHITE);
    printRusCentered(28, "Я тебя очень");
    printRusCentered(40, "сильно люблю =*");
    display.display();
    soundPowerOff();
    delay(1300);
  }

  goSleepHardware(autoSleep);
}

void showSplashScreen() {
  display.clearDisplay();
  drawScaledHeart(2, 3);
  printRusCentered(39, "Частичка моей");
  printRusCentered(51, "души с тобой");
  display.display();

  unsigned long splashStart = millis();
  soundStart();
  while (millis() - splashStart < SPLASH_SHOW_MS) {
    delay(20);
  }
}
void drawScreen() {
  unsigned long now = millis();
  display.clearDisplay();
  display.setTextSize(1);

  if (showNote) {
    display.drawRoundRect(2, 2, 124, 60, 6, SSD1306_WHITE);
    display.drawBitmap(60, 8, heart_bmp, 8, 8, SSD1306_WHITE);
    String noteStr = String(loveNotes[currentNote]);
    int nlIdx = noteStr.indexOf('\n');
    if (nlIdx != -1) {
      String line1 = noteStr.substring(0, nlIdx);
      String line2 = noteStr.substring(nlIdx + 1);
      printRusCentered(24, line1.c_str());
      printRusCentered(36, line2.c_str());
    } else {
      printRusCentered(28, noteStr.c_str());
    }
    display.display();
    return;
  }

  display.drawBitmap(0, 0, heart_bmp, 8, 8, SSD1306_WHITE);
  char topBar[32];
  snprintf(topBar, sizeof(topBar), "ЛЮБ:%d%% ЕДА:%d%%", love, hunger);
  printRus(12, 0, topBar);
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  if (isAway) {
    printRusCentered(22, "Котик обиделся :(");
    printRusCentered(36, "Нажми [BOOT] чтобы");
    printRusCentered(46, "обнять его <3");
    display.display();
    return;
  }

  bool isNightSleep = (!showKissHearts && actionText.length() == 0 &&
                       love >= 85 && hunger >= 85 &&
                       (now - lastActivity >= NIGHT_CAT_MS));
  int catX = 48;
  int catY = isNightSleep ? 20 : (18 + (frame % 2));
  const unsigned char* sprite = (isNightSleep || showKissHearts || frame == 3) ? cat_idle2 : cat_idle1;
  drawSprite16x16(sprite, catX, catY);

  if (isNightSleep) {
    int zShift = (frame % 2) * 2;
    display.setCursor(84, 28 - zShift);
    display.print("z");
    display.setCursor(92, 22 + zShift);
    display.print("Z");
    display.setCursor(100, 16 - zShift);
    display.print("z");
  } else if (!showHearts && !showKissHearts) {
    unsigned long heartElapsed = now - idleHeartTimer;
    if (heartElapsed < 1800) {
      int rise = (heartElapsed * 12) / 1800;
      int sway = ((heartElapsed / 450) % 2) * 2;
      display.drawBitmap(85 + sway, 26 - rise, heart_bmp, 8, 8, SSD1306_WHITE);
    } else if (heartElapsed >= IDLE_HEART_MS) {
      idleHeartTimer = now;
    }
  }

  if (showHearts) {
    int offset = (frame % 2) * 3;
    display.drawBitmap(28, 24 - offset, heart_bmp, 8, 8, SSD1306_WHITE);
    display.drawBitmap(90, 20 + offset, heart_bmp, 8, 8, SSD1306_WHITE);
  }
  if (showKissHearts) {
    int offset = (frame % 2) * 3;
    display.drawBitmap(20, 26 - offset, heart_bmp, 8, 8, SSD1306_WHITE);
    display.drawBitmap(34, 15 + offset, heart_bmp, 8, 8, SSD1306_WHITE);
    display.drawBitmap(86, 15 - offset, heart_bmp, 8, 8, SSD1306_WHITE);
    display.drawBitmap(100, 26 + offset, heart_bmp, 8, 8, SSD1306_WHITE);
  }

  if (actionText.length() > 0) {
    printRusCentered(50, actionText.c_str());
  }

  display.display();
}

void setup() {
  rtc_gpio_deinit(GPIO_NUM_0);
  disableAmp();
  pinMode(BTN_FEED, INPUT_PULLUP);
  pinMode(BTN_LOVE, INPUT_PULLUP);
  pinMode(BTN_NOTE, INPUT_PULLUP);

  esp_sleep_wakeup_cause_t wakeupCause = esp_sleep_get_wakeup_cause();

  prefs.begin("lovepet", false);
  hunger = prefs.getInt("hunger", 85);
  love = prefs.getInt("love", 85);
  isAway = prefs.getBool("away", false);

  // Тихое фоновое пробуждение по таймеру каждые 15 минут (без включения экрана)
  if (wakeupCause == ESP_SLEEP_WAKEUP_TIMER) {
    if (!isAway) {
      uint32_t sleepAccum = prefs.getULong("sleepAccum", 0) + (uint32_t)WAKE_TICK_SEC;
      if (sleepAccum >= DECAY_PERIOD_SEC) {
        int steps = sleepAccum / DECAY_PERIOD_SEC;
        sleepAccum = sleepAccum % DECAY_PERIOD_SEC;
        hunger = max(0, hunger - DECAY_AMOUNT * steps);
        love = max(0, love - DECAY_AMOUNT * steps);
        if (hunger == 0 || love == 0) {
          isAway = true;
        }
        saveState();
      }
      prefs.putULong("sleepAccum", sleepAccum);
    }
    prefs.end();
    startDeepSleepPins(true);
  }

  // Пауза для стабилизации напряжения батареи перед стартом OLED-дисплея
  delay(150);

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(100000);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    delay(50);
    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
      display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    }
  }
  display.ssd1306_command(SSD1306_DISPLAYON);
  display.clearDisplay();
  display.display();
  display.setTextColor(SSD1306_WHITE);

  bool wokeByBoot = (wakeupCause == ESP_SLEEP_WAKEUP_EXT1);
  bool wokeByReset = (esp_reset_reason() == ESP_RST_EXT);
  bool wasManualOff = prefs.getBool("manualOff", false);
  prefs.putBool("manualOff", false);
  randomSeed((uint32_t)esp_random());

  if ((wokeByBoot && wasManualOff) || wokeByReset) {
    showSplashScreen();
  }

  unsigned long waitBtn = millis();
  while (digitalRead(BTN_NOTE) == LOW && (millis() - waitBtn < 2000)) {
    delay(20);
  }
  lastActivity = millis();
  idleHeartTimer = millis();
  lastDecay = millis();
  drawScreen();
}

void closeNoteAndRefresh() {
  showNote = false;
  lastActivity = millis();
  drawScreen();
  soundNoteClose();
}

void loop() {
  unsigned long now = millis();
  if (now - lastActivity >= AUTO_SLEEP_MS) {
    enterDeepSleep(true);
  }
  if (showNote && (now - noteTimer >= NOTE_SHOW_MS)) {
    closeNoteAndRefresh();
  }
  if (actionText.length() > 0 && now - actionTimer > 1600) {
    actionText = "";
    showHearts = false;
    showKissHearts = false;
  }

  if (digitalRead(BTN_NOTE) == LOW) {
    unsigned long pressStart = millis();
    bool longPressed = false;
    while (digitalRead(BTN_NOTE) == LOW) {
      if (millis() - pressStart >= LONG_PRESS_MS) {
        longPressed = true;
        break;
      }
      delay(20);
    }
    lastActivity = millis();
    if (longPressed) {
      enterDeepSleep(false);
    } else if (millis() - pressStart > 40) {
      if (showNote) {
        if (millis() - noteTimer > 450) {
          closeNoteAndRefresh();
        }
      } else if (isAway) {
        isAway = false;
        hunger = 70;
        love = 70;
        lastDecay = millis();
        prefs.putULong("sleepAccum", 0);
        actionText = "Я тебя люблю <3";
        actionTimer = millis();
        saveState();
        drawScreen();
        soundLove();
      } else {
        showNote = true;
        noteTimer = millis();
        currentNote = random(0, notesCount);
        drawScreen();
        soundNoteOpen();
      }
      delay(150);
    }
  } else if (showNote) {
    // Игнорируем случайные помехи первые 450 мс после открытия записки
    if ((now - noteTimer > 450) && (isButtonPressed(BTN_FEED) || isButtonPressed(BTN_LOVE))) {
      closeNoteAndRefresh();
      while (digitalRead(BTN_FEED) == LOW || digitalRead(BTN_LOVE) == LOW) delay(20);
      delay(80);
    }
  } else if (!isAway) {
    bool feedPressed = isButtonPressed(BTN_FEED);
    bool lovePressed = isButtonPressed(BTN_LOVE);
    if (feedPressed || lovePressed) {
      unsigned long comboStart = millis();
      while (millis() - comboStart < COMBO_WINDOW_MS) {
        if (digitalRead(BTN_FEED) == LOW) feedPressed = true;
        if (digitalRead(BTN_LOVE) == LOW) lovePressed = true;
        if (feedPressed && lovePressed) break;
        delay(10);
      }

      lastActivity = millis();
      if (feedPressed && lovePressed) {
        hunger = 100;
        love = 100;
        actionText = "ЧМОК! ЛЮБЛЮ <3";
        showKissHearts = true;
        showHearts = false;
        actionTimer = millis();
        saveState();
        drawScreen();
        soundKiss();
      } else if (feedPressed) {
        hunger = min(100, hunger + 15);
        actionText = "НЯМ-НЯМ! :3";
        actionTimer = millis();
        saveState();
        drawScreen();
        soundFeed();
      } else if (lovePressed) {
        love = min(100, love + 15);
        actionText = "МУРРР... <3";
        showHearts = true;
        actionTimer = millis();
        saveState();
        drawScreen();
        soundLove();
      }
      while (digitalRead(BTN_FEED) == LOW || digitalRead(BTN_LOVE) == LOW) delay(20);
      delay(80);
    }
  }

  if (!isAway && now - lastDecay >= (DECAY_PERIOD_SEC * 1000UL)) {
    lastDecay = now;
    hunger = max(0, hunger - DECAY_AMOUNT);
    love = max(0, love - DECAY_AMOUNT);
    if (hunger == 0 || love == 0) {
      isAway = true;
      drawScreen();
      soundSad();
    }
    saveState();
  }

  if (now - animTimer >= 450) {
    animTimer = now;
    frame = (frame + 1) % 4;
    drawScreen();
  }
}
