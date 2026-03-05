#pragma once

// NTP — UTC+3 Türkiye
#define UTC_OFFSET_SEC (3 * 3600)

// BMP180 I2C: SDA=D7(GPIO13)  SCL=D5(GPIO14)
#define BMP_SDA D7
#define BMP_SCL D5

// WiFi sıfırlama: NodeMCU FLASH butonu = GPIO0
// 5 saniye basılı tutunca WiFi ayarları silinir, captive portal yeniden açılır
#define WIFI_RESET_BTN     0
#define WIFI_RESET_HOLD_MS 5000

// Buzzer: D6 (GPIO12) — aktif HIGH
#define BUZZER_PIN D6
