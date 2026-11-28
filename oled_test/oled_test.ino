// ESP32-C3 0.42" OLED (72x40, SSD1306) 測試程式
// 1. 掃描候選 I2C 腳位組合，找出 OLED（0x3C/0x3D）實際接在哪兩支腳
// 2. 用找到的腳位初始化 U8g2，畫外框（檢查可視區偏移）、文字、計數器
// 3. 板載 LED（GPIO8，低電位亮）每秒閃爍；按 BOOT（GPIO9）切換畫面反白
//
// 編譯選項：Board = ESP32C3 Dev Module, USB CDC On Boot = Enabled

#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

#define LED_PIN 8    // 板載 LED，低電位點亮
#define BOOT_PIN 9   // BOOT 按鈕，按下 = LOW

struct PinPair { uint8_t sda, scl; };
// 依可能性排序：此類板常見 SDA=5/SCL=6，其次是圖上標示的 SDA=8/SCL=9
static const PinPair CANDIDATES[] = { {5, 6}, {6, 5}, {8, 9}, {9, 8} };

static U8G2 *u8g2 = nullptr;
static uint8_t foundSda = 255, foundScl = 255, foundAddr = 0;

static uint8_t scanBus(uint8_t sda, uint8_t scl) {
  Wire.begin(sda, scl, 100000);
  uint8_t hit = 0;
  Serial.printf("掃描 SDA=GPIO%u SCL=GPIO%u:", sda, scl);
  for (uint8_t a = 0x08; a < 0x78; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf(" 0x%02X", a);
      if ((a == 0x3C || a == 0x3D) && !hit) hit = a;
    }
  }
  Serial.println(hit ? "  <- 找到 OLED" : "  (無)");
  Wire.end();
  return hit;
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);
  Serial.begin(115200);
  delay(1500);  // 等 USB CDC 連上
  Serial.println("\n=== ESP32-C3 OLED 測試 ===");

  for (const auto &p : CANDIDATES) {
    uint8_t a = scanBus(p.sda, p.scl);
    if (a) { foundSda = p.sda; foundScl = p.scl; foundAddr = a; break; }
  }

  if (!foundAddr) {
    Serial.println("錯誤：所有候選腳位都找不到 OLED。LED 快閃表示失敗。");
    return;
  }
  Serial.printf("OLED 位址 0x%02X，SDA=GPIO%u，SCL=GPIO%u\n", foundAddr, foundSda, foundScl);

  u8g2 = new U8G2_SSD1306_72X40_ER_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE, foundScl, foundSda);
  u8g2->setI2CAddress(foundAddr << 1);
  u8g2->begin();
  u8g2->setContrast(255);
  pinMode(BOOT_PIN, INPUT_PULLUP);
}

void loop() {
  static uint32_t lastBlink = 0, counter = 0;
  static bool led = false, inverted = false, lastBtn = true;

  if (!u8g2) {  // 失敗：LED 快閃
    digitalWrite(LED_PIN, (millis() / 100) % 2);
    return;
  }

  bool btn = digitalRead(BOOT_PIN);
  if (lastBtn && !btn) {
    inverted = !inverted;
    Serial.printf("BOOT 按下，反白=%d\n", inverted);
  }
  lastBtn = btn;

  if (millis() - lastBlink >= 1000) {
    lastBlink = millis();
    led = !led;
    digitalWrite(LED_PIN, led ? LOW : HIGH);
    counter++;
  }

  u8g2->clearBuffer();
  u8g2->setDrawColor(1);
  if (inverted) u8g2->drawBox(0, 0, 72, 40);
  u8g2->setDrawColor(inverted ? 0 : 1);
  u8g2->drawFrame(0, 0, 72, 40);          // 外框四邊都要完整可見
  u8g2->setFont(u8g2_font_6x10_tf);
  u8g2->drawStr(3, 10, "ESP32-C3");
  char buf[20];
  snprintf(buf, sizeof(buf), "SDA%u SCL%u", foundSda, foundScl);
  u8g2->drawStr(3, 22, buf);
  snprintf(buf, sizeof(buf), "t=%lu", (unsigned long)counter);
  u8g2->drawStr(3, 34, buf);
  // 右下角跑動的點，確認畫面持續更新
  u8g2->drawBox(60 + (counter % 2) * 4, 30, 3, 3);
  u8g2->sendBuffer();
  delay(20);
}
