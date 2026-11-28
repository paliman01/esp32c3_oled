# ESP32-C3 OLED 開發板接腳整理（來源：ESP32-C3-OLED.png）

板子：ESP32-C3 SuperMini 搭載 0.42" OLED（72×40，SSD1306 控制器，I2C）
USB：Type-C，接 C3 內建 USB-Serial/JTAG（GPIO18/19，未引出）

## 左排（由上而下）

| 腳位 | 功能 | 備註 |
|---|---|---|
| 5V | 電源 | USB 5V 直通 |
| GND | 地 | |
| 3.3V | 電源輸出 | LDO 輸出，外接負載勿過大 |
| GPIO20 | UART0 RX | |
| GPIO21 | UART0 TX | |
| GPIO2 | A2（ADC1_CH2） | ⚠ Strapping pin，開機時勿被拉低 |
| GPIO1 | A1（ADC1_CH1） | |
| GPIO0 | A0（ADC1_CH0） | |

## 右排（由上而下）

| 腳位 | 功能 | 備註 |
|---|---|---|
| GPIO10 | 一般 IO | |
| GPIO9 | I2C SCL（Arduino 預設） | ⚠ BOOT 按鈕、Strapping pin（開機時拉低 = 下載模式） |
| GPIO8 | I2C SDA（Arduino 預設） | ⚠ 板載 LED（低電位亮）、Strapping pin |
| GPIO7 | SPI SS | |
| GPIO6 | SPI MOSI | 板載 OLED SCL（已實測確認） |
| GPIO5 | SPI MISO（圖上誤植 MSIO）/ A5 | ADC2，Wi-Fi 啟用時不可用；板載 OLED SDA（已實測確認） |
| GPIO4 | A4（ADC1_CH4） | Arduino SPI 預設 SCK（圖上未標） |
| GPIO3 | A3（ADC1_CH3） | |

## 板載元件

- 板載 LED：GPIO8（低電位點亮）
- BOOT 按鈕：GPIO9（按下 = LOW，可當一般使用者按鈕）
- RST 按鈕：EN
- OLED：0.42" 72×40，I2C 位址 0x3C。實測接線為 **SDA=GPIO5、SCL=GPIO6**（與圖上標示的 GPIO8/9 預設 I2C 不同；2026-11-28 以 oled_test 掃描確認）
  - U8g2：`U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, 6, 5);`
  - 72×40 可視區在 SSD1306 128×64 緩衝中有偏移（約 x+28, y+24），若用 Adafruit_SSD1306 需自行處理偏移

## 腳位分配規劃原則

1. **最安全的自由 IO**：GPIO0、1、3、4、7、10、20、21（不用序列埠時）
2. **類比輸入**：只用 ADC1（GPIO0–4）；GPIO5 為 ADC2，開 Wi-Fi 後無法讀
3. **避開 Strapping**：GPIO2、8、9 接外部電路時，確保開機瞬間不會被拉低
4. **OLED 衝突**：OLED 佔用 GPIO5/6，因此 SPI 的 MISO/MOSI 不能再使用預設腳，SPI 需改到其他腳（C3 的 SPI 可任意映射，例如 SCK=4、MOSI=7、MISO=10、CS=3）
5. **外接 I2C 感測器**：可與 OLED 共用同一條 I2C 匯流排（只要位址不衝突）
6. **除錯輸出**：用 USB CDC（Arduino 需開 `USB CDC On Boot: Enabled`），保留 GPIO20/21 給外部 UART 裝置
