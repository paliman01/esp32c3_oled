// ESP32-C3 0.42" OLED Wi-Fi 時鐘
//
// 首次開機（或未設定 Wi-Fi）：板子開啟熱點「C3-Clock」，密碼為 OLED 上顯示的 8 位數字
//   （每次進入設定模式隨機產生）。用手機連上後會自動跳出設定頁
//   （若沒跳出，瀏覽器開 http://192.168.4.1），選 Wi-Fi、輸入密碼後儲存。
// 已有 Wi-Fi 設定但開機時連不上（例如停電後路由器還沒開好）：先進設定模式，
//   若 2 分鐘內沒有手機連上熱點，就自動重開機再試一次已存的 Wi-Fi。
// 連上 Wi-Fi 後以 NTP 對時，時區台灣（UTC+8）。
// 為減少 OLED 烙印：夜間（22:00–07:00）自動調暗，畫面每分鐘微幅位移。
//
// BOOT 鍵（GPIO9）：
//   短按：切換 時鐘 / 資訊頁（IP、訊號強度）
//   長按 3 秒：清除 Wi-Fi 設定並重開機，回到設定模式
//
// 編譯選項：Board = ESP32C3 Dev Module, USB CDC On Boot = Enabled

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <U8g2lib.h>
#include <time.h>

// ---- 硬體（已實測） ----
#define OLED_SDA 5
#define OLED_SCL 6
#define LED_PIN 8    // 低電位亮
#define BTN_PIN 9   // 按下 = LOW

// ---- 設定 ----
static const char *AP_SSID = "C3-Clock";
static const char *TZ_INFO = "CST-8";  // 台灣 UTC+8，無日光節約
static const char *NTP1 = "time.stdtime.gov.tw";
static const char *NTP2 = "pool.ntp.org";
static const uint32_t CONNECT_TIMEOUT_MS = 20000;
static const uint32_t PORTAL_IDLE_RETRY_MS = 120000;  // 設定模式無人連線多久後重試已存 Wi-Fi
static const uint32_t LONG_PRESS_MS = 3000;
static const uint8_t CONTRAST_DAY = 128;
static const uint8_t CONTRAST_NIGHT = 4;
static const int NIGHT_START_HOUR = 22, NIGHT_END_HOUR = 7;

U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, OLED_SCL, OLED_SDA);
Preferences prefs;
WebServer server(80);
DNSServer dns;

static bool portalMode = false;
static bool showInfo = false;
static String savedSsid, savedPass;
static String apPass;          // 本次設定模式的熱點密碼
static String scanOptions;     // 快取的 Wi-Fi 掃描結果（HTML <option>）
static uint32_t portalIdleSince = 0;

static const char *WDAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// ---------- 顯示 ----------
static void drawCentered(const char *s, int y) {
  int w = u8g2.getStrWidth(s);
  u8g2.drawStr((72 - w) / 2, y, s);
}

static void showMessage(const char *l1, const char *l2 = "", const char *l3 = "") {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);
  drawCentered(l1, 10);
  drawCentered(l2, 22);
  drawCentered(l3, 34);
  u8g2.sendBuffer();
}

static void setContrastFor(const struct tm &t) {
  static int current = -1;
  bool night = t.tm_hour >= NIGHT_START_HOUR || t.tm_hour < NIGHT_END_HOUR;
  int want = night ? CONTRAST_NIGHT : CONTRAST_DAY;
  if (want != current) {
    u8g2.setContrast(want);
    current = want;
  }
}

static void drawClock() {
  struct tm t;
  bool synced = getLocalTime(&t, 0) && t.tm_year > (2020 - 1900);
  bool online = WiFi.status() == WL_CONNECTED;
  char buf[24];

  u8g2.clearBuffer();
  if (!synced) {
    u8g2.setFont(u8g2_font_5x8_tf);
    drawCentered(online ? "WiFi OK" : "No WiFi", 14);
    int dots = (millis() / 400) % 4;
    snprintf(buf, sizeof(buf), "%s%.*s", online ? "NTP sync" : "Retrying", dots, "...");
    drawCentered(buf, 28);
  } else if (showInfo) {
    setContrastFor(t);
    u8g2.setFont(u8g2_font_5x8_tf);
    u8g2.drawStr(0, 8, online ? WiFi.SSID().substring(0, 14).c_str() : "No WiFi");
    u8g2.drawStr(0, 18, online ? WiFi.localIP().toString().c_str() : "-");
    snprintf(buf, sizeof(buf), "RSSI %ddBm", online ? (int)WiFi.RSSI() : 0);
    u8g2.drawStr(0, 28, buf);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    u8g2.drawStr(0, 38, buf);
  } else {
    setContrastFor(t);
    // 防烙印：每分鐘整體位移 x∈{-1,0,1}、y∈{0,-1}
    const int sx = (t.tm_min % 3) - 1;
    const int sy = -((t.tm_min / 3) % 2);

    // 每個數字與冒號各自放在固定格子內繪製：冒號閃爍時只是不畫，
    // 不用空白字元替代（空白與冒號寬度不同會讓數字左右跳動）
    u8g2.setFont(u8g2_font_logisoso20_tn);
    const int dw = u8g2.getStrWidth("8");   // 數字格寬
    const int cw = u8g2.getStrWidth(":");   // 冒號格寬
    const int gap = 1;
    int x = (72 - (4 * dw + cw + 4 * gap)) / 2 + sx;
    int digits[4] = {t.tm_hour / 10, t.tm_hour % 10, t.tm_min / 10, t.tm_min % 10};
    for (int i = 0; i < 4; i++) {
      if (i == 2) {
        if (t.tm_sec % 2 == 0) u8g2.drawStr(x, 22 + sy, ":");
        x += cw + gap;
      }
      char d[2] = {char('0' + digits[i]), 0};
      u8g2.drawStr(x + (dw - u8g2.getStrWidth(d)) / 2, 22 + sy, d);  // 窄字（如 1）在格內置中
      x += dw + gap;
    }

    // 下排：日期 星期 秒
    u8g2.setFont(u8g2_font_5x8_tf);
    snprintf(buf, sizeof(buf), "%02d/%02d %s", t.tm_mon + 1, t.tm_mday, WDAY[t.tm_wday]);
    u8g2.drawStr(1 + sx, 38 + sy, buf);
    snprintf(buf, sizeof(buf), "%02d", t.tm_sec);
    u8g2.drawStr(72 - u8g2.getStrWidth(buf) - 1 + sx, 38 + sy, buf);

    // 斷線時右上角顯示小叉
    if (!online) {
      u8g2.drawLine(68, 0, 71, 3);
      u8g2.drawLine(71, 0, 68, 3);
    }
  }
  u8g2.sendBuffer();
}

// ---------- 設定網頁 ----------
static String htmlEscape(const String &s) {
  String o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default: o += c;
    }
  }
  return o;
}

// 掃描一次並快取結果；只在進入設定模式時與使用者按「重新掃描」時執行，
// 避免手機的連線偵測請求每次都觸發好幾秒的阻塞掃描
static void scanWifi() {
  int n = WiFi.scanNetworks();
  scanOptions = "";
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    String esc = htmlEscape(ssid);
    if (ssid.isEmpty() || scanOptions.indexOf("value=\"" + esc + "\"") >= 0) continue;
    scanOptions += "<option value=\"" + esc + "\">" + esc + " (" + String(WiFi.RSSI(i)) + "dBm)</option>";
  }
  WiFi.scanDelete();
  Serial.printf("掃描到 %d 個網路\n", n);
}

static void handleRoot() {
  String page =
      "<!doctype html><html><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>C3-Clock 設定</title><style>"
      "body{font-family:sans-serif;max-width:360px;margin:24px auto;padding:0 16px}"
      "input,select,button{width:100%;padding:10px;margin:6px 0 14px;box-sizing:border-box;font-size:16px}"
      "</style></head><body><h2>C3-Clock Wi-Fi 設定</h2>"
      "<form method='POST' action='/save'>"
      "<label>選擇網路</label><select name='sel' onchange=\"document.getElementById('s').value=this.value\">"
      "<option value=''>-- 掃描結果 --</option>" + scanOptions + "</select>"
      "<label>SSID</label><input id='s' name='ssid' required maxlength='32'>"
      "<label>密碼</label><input name='pass' type='password' maxlength='64'>"
      "<button type='submit'>儲存並重新開機</button></form>"
      "<form method='POST' action='/rescan'><button type='submit'>重新掃描</button></form>"
      "</body></html>";
  server.send(200, "text/html; charset=utf-8", page);
}

static void handleRescan() {
  scanWifi();
  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "");
}

static void handleSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  if (ssid.isEmpty()) {
    server.send(400, "text/plain; charset=utf-8", "SSID 不可空白");
    return;
  }
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  server.send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset='utf-8'><meta name='viewport' content='width=device-width'>"
              "<p>已儲存，板子將重新開機並連線到 " + htmlEscape(ssid) + "。</p>");
  Serial.printf("已儲存 Wi-Fi：%s，重新開機\n", ssid.c_str());
  showMessage("Saved!", "Rebooting...");
  delay(1500);
  ESP.restart();
}

static void startPortal() {
  portalMode = true;
  // 停止 STA 重連並清掉驅動層記住的 AP，避免背景重試舊網路而切換頻道、干擾熱點
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_AP_STA);  // STA 只用於掃描
  scanWifi();              // 在開熱點前先掃描一次，此時沒有手機連線不會受影響

  // 每次進入設定模式隨機產生 8 位數字密碼，只顯示在 OLED 上
  char pw[9];
  for (int i = 0; i < 8; i++) pw[i] = '0' + (esp_random() % 10);
  pw[8] = 0;
  apPass = pw;
  WiFi.softAP(AP_SSID, apPass.c_str());
  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // 預設功率下此類板熱點常常搜尋不到
  delay(100);

  IPAddress ip = WiFi.softAPIP();
  dns.start(53, "*", ip);  // 所有網域都導向本機 → 手機自動跳出設定頁
  server.on("/", handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/rescan", HTTP_POST, handleRescan);
  server.onNotFound([]() {
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
  portalIdleSince = millis();
  Serial.printf("設定模式：熱點 %s（密碼見 OLED），開啟 http://%s\n", AP_SSID, ip.toString().c_str());
  String l2 = "PW " + apPass;
  showMessage(AP_SSID, l2.c_str(), ip.toString().c_str());
}

// ---------- Wi-Fi 連線 ----------
static bool connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  // SuperMini 類板子天線較弱，降低發射功率反而常能改善連線穩定度
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  Serial.printf("連線到 %s ", savedSsid.c_str());

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_TIMEOUT_MS) {
    char l3[16];
    snprintf(l3, sizeof(l3), "%lus", (unsigned long)((CONNECT_TIMEOUT_MS - (millis() - start)) / 1000));
    showMessage("Connecting", savedSsid.substring(0, 14).c_str(), l3);
    digitalWrite(LED_PIN, (millis() / 250) % 2);
    Serial.print('.');
    delay(250);
  }
  digitalWrite(LED_PIN, HIGH);
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(" 失敗");
    return false;
  }
  Serial.printf(" 成功，IP=%s RSSI=%d\n", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  configTzTime(TZ_INFO, NTP1, NTP2);
  return true;
}

// ---------- 按鍵 ----------
static void handleButton() {
  static bool last = true;
  static uint32_t downAt = 0;
  static bool longFired = false;
  bool now = digitalRead(BTN_PIN);

  if (last && !now) { downAt = millis(); longFired = false; }
  if (!now && !longFired && millis() - downAt >= LONG_PRESS_MS) {
    longFired = true;
    Serial.println("長按：清除 Wi-Fi 設定");
    prefs.remove("ssid");
    prefs.remove("pass");
    showMessage("WiFi reset", "Rebooting...");
    delay(1000);
    ESP.restart();
  }
  if (!last && now && !longFired && millis() - downAt > 30) {
    showInfo = !showInfo;
  }
  last = now;
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);
  pinMode(BTN_PIN, INPUT_PULLUP);
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== C3 Wi-Fi Clock ===");

  u8g2.begin();
  u8g2.setContrast(CONTRAST_DAY);
  showMessage("C3 Clock", "starting");

  WiFi.persistent(false);  // Wi-Fi 帳密只存在自己的 Preferences，不讓驅動另存一份
  prefs.begin("wifi", false);
  savedSsid = prefs.getString("ssid", "");
  savedPass = prefs.getString("pass", "");

  if (savedSsid.isEmpty()) {
    Serial.println("尚未設定 Wi-Fi");
    startPortal();
  } else if (!connectWifi()) {
    startPortal();
  }
}

void loop() {
  handleButton();

  if (portalMode) {
    dns.processNextRequest();
    server.handleClient();
    digitalWrite(LED_PIN, (millis() / 1000) % 2);  // 設定模式：LED 慢閃

    // 已有存好的 Wi-Fi 但開機時連不上：沒人在設定就定期重開機重試
    if (!savedSsid.isEmpty()) {
      if (WiFi.softAPgetStationNum() > 0) {
        portalIdleSince = millis();
      } else if (millis() - portalIdleSince >= PORTAL_IDLE_RETRY_MS) {
        Serial.println("設定模式閒置，重開機重試已存 Wi-Fi");
        ESP.restart();
      }
    }
    return;
  }

  static uint32_t lastDraw = 0;
  if (millis() - lastDraw >= 100) {
    lastDraw = millis();
    drawClock();
  }
  delay(5);
}
