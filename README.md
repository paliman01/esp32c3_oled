# ESP32-C3 0.42" OLED

ESP32-C3 SuperMini 搭載 0.42 吋 OLED（72×40，SSD1306）開發板的範例程式。

- [PINOUT.md](PINOUT.md)：接腳整理與腳位分配原則（OLED 實測接在 SDA=GPIO5、SCL=GPIO6，位址 0x3C）
- [oled_test](oled_test/oled_test.ino)：掃描 I2C 腳位找出 OLED，畫測試畫面；LED 閃爍、BOOT 鍵反白
- [wifi_clock](wifi_clock/wifi_clock.ino)：Wi-Fi NTP 時鐘（台灣時區）
  - 首次開機開啟熱點 `C3-Clock`，密碼是 OLED 上顯示的 8 位數字（每次隨機產生）；手機連上後在設定頁輸入 Wi-Fi（http://192.168.4.1）
  - 開機時連不上已存的 Wi-Fi（例如停電後路由器較晚開機）：進入設定模式，2 分鐘內沒人連上熱點就自動重開機再試
  - 夜間 22:00–07:00 自動調暗，畫面每分鐘微幅位移以減少 OLED 烙印
  - BOOT 短按：切換時鐘／資訊頁；長按 3 秒：清除 Wi-Fi 設定

## 編譯

Arduino IDE 或 arduino-cli，需要 ESP32 板子套件（3.x）與 U8g2 函式庫。

- Board：ESP32C3 Dev Module
- USB CDC On Boot：Enabled

```bash
arduino-cli compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc wifi_clock
arduino-cli upload -p COM6 --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc wifi_clock
```
