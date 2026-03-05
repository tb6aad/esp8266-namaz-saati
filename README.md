# ESP8266 OLED Namaz Saati

NodeMCU ESP8266 tabanlı, OLED ekranlı, namaz vakitlerini gösteren akıllı masa saati.

---

## Donanım

| Bileşen | Model | Bağlantı |
|---|---|---|
| Mikrodenetleyici | NodeMCU v2 (ESP8266) | — |
| OLED Ekran | Seeed Grove 1.12" SH1107 128×128 | SCL=D1, SDA=D2 |
| Sıcaklık Sensörü | BMP180 | SCL=D5, SDA=D7 |
| Buzzer | Aktif buzzer (5V) | D6 (GPIO12) |
| WiFi Reset Butonu | NodeMCU dahili FLASH butonu | GPIO0 |
| LED | NodeMCU dahili LED | GPIO2 / D4 (active-low) |

> **Not:** OLED ve BMP180 farklı I2C hatları kullanır. OLED için U8g2'nin yazılımsal I2C'si (D1/D2), BMP180 için Wire kütüphanesi (D5/D7) kullanılır.

---

## Özellikler

### 1. Ekran Düzeni
- **Üst alan:** Büyük font ile HH:MM:SS dijital saat (ortalanmış)
- **Orta satır:** Sol tarafta gün/tarih (`Sal 04 Mar`), sağ tarafta sıcaklık (`22.5C`)
- **Ayırıcı çizgi**
- **Alt alan:** 6 namaz vakti listesi (İmsak, Güneş, Öğle, İkindi, Akşam, Yatsı)
  - Sıradaki vakit ters video (beyaz kutu) ile vurgulanır
  - Vurgulu satırda vakit adı ve saati yerine **kalan süre** gösterilir (`1s 23dk` veya `45dk`)
- Köşe yuvarlak çerçeve
- Ekran 90° saat yönünde döndürülmüş (`U8G2_R1`)

### 2. WiFi Bağlantısı — Captive Portal
- Kayıtlı WiFi yoksa otomatik olarak **"OledSaat"** adında şifresiz bir erişim noktası açar
- Telefon/bilgisayar ile bağlanınca tarayıcı otomatik açılır (captive portal)
- `192.168.4.1` adresinden WiFi ağı seçilip şifre girilir
- Kimlik bilgileri ESP8266 EEPROM'una kaydedilir, bir daha sorulmaz
- Portal 3 dakika bağlantı olmazsa cihaz yeniden başlar

### 3. Otomatik Konum Tespiti
- WiFi bağlandıktan sonra `ip-api.com` API'sine HTTP isteği atılır
- ISP IP adresine göre şehir, enlem, boylam ve zaman dilimi otomatik tespit edilir
- Hesap veya API anahtarı gerekmez
- Konum bilgisi LittleFS flash belleğe kaydedilir

### 4. Namaz Vakitleri — Aladhan API
- Tespit edilen koordinatlara ve Diyanet metoduna (method=13) göre vakitler çekilir
- API: `https://api.aladhan.com/v1/timings/{epoch}?latitude=...&longitude=...&method=13&timezonestring=...`
- Kayıt üyeliği gerektirmez
- Günlük bir kez çekilir, LittleFS'e önbelleğe alınır
- Gece yarısı önbellek temizlenir ve yeni gün vakitleri çekilir
- WiFi yoksa veya API başarısız olursa 30 saniyede bir tekrar denenir

### 5. NTP Saati
- `pool.ntp.org` üzerinden UTC+3 saati alınır
- 5 saniyede bir güncellenir

### 6. Sıcaklık Okuma
- BMP180 sensöründen 5 saniyede bir sıcaklık okunur
- Sensör bulunamazsa ekranda `--C` gösterilir

### 7. Ezan Alarmı
- Her namaz vakti geldiğinde:
  - Buzzer 5 saniye boyunca çalar
  - Dahili LED 500ms aralıklarla 5 saniye yanıp söner
- Her vakit günde yalnızca bir kez tetiklenir

### 8. WiFi Sıfırlama (FLASH Butonu)
- FLASH butonuna (GPIO0) **5 saniye** basılı tutulunca:
  - 2. saniyeden itibaren ekranda geri sayım gösterilir
  - 5. saniyede buzzer 0.5 sn bip çalar
  - WiFi ayarları ve konum/vakit önbelleği silinir
  - Cihaz yeniden başlar ve "OledSaat" portalı açılır

---

## Yazılım Bağımlılıkları (PlatformIO)

```ini
[env:nodemcuv2]
platform      = espressif8266
board         = nodemcuv2
framework     = arduino
lib_deps =
    olikraus/U8g2
    adafruit/Adafruit BMP085 Library
    arduino-libraries/NTPClient
    bblanchon/ArduinoJson
    tzapu/WiFiManager
upload_speed  = 921600
monitor_speed = 115200
board_build.filesystem = littlefs
```

---

## Dosya Yapısı

```
esp8266-oled-test/
├── include/
│   └── config.h          # Pin tanımları, sabit değerler
├── src/
│   └── main.cpp          # Ana kod
└── platformio.ini
```

### config.h

```cpp
#define UTC_OFFSET_SEC     (3 * 3600)   // UTC+3 Türkiye
#define BMP_SDA            D7
#define BMP_SCL            D5
#define WIFI_RESET_BTN     0            // GPIO0 — FLASH butonu
#define WIFI_RESET_HOLD_MS 5000         // 5 saniye basılı tut
#define BUZZER_PIN         D6           // Aktif HIGH buzzer
```

---

## İlk Kullanım

1. Kodu yükleyin (`pio run -t upload`)
2. Filesystem imajını da yükleyin (`pio run -t uploadfs`) — ilk kurulumda gerekebilir
3. Cihazı açın; ekranda "WiFi baglaniyor..." görünür
4. "OledSaat" WiFi ağına bağlanın (şifresiz)
5. Otomatik açılan sayfadan (veya `192.168.4.1`) ağınızı seçip şifrenizi girin
6. Cihaz bağlanır, konumu tespit eder, namaz vakitlerini çeker ve saati göstermeye başlar

---

## Yeniden Üretim Promptu

Aşağıdaki prompt ile bu projeyi sıfırdan yeniden oluşturabilirsiniz:

---

> **PlatformIO projesi oluştur:** NodeMCU v2 (ESP8266), Arduino framework.
>
> **Donanım:**
> - Seeed Grove 1.12" OLED (SH1107, 128×128) — U8g2 kütüphanesi, SW I2C, SCL=D1, SDA=D2, `U8G2_SH1107_PIMORONI_128X128_F_SW_I2C`, `U8G2_R1` (90° CW döndürülmüş)
> - BMP180 sıcaklık sensörü — Adafruit BMP085 kütüphanesi, Wire, SDA=D7, SCL=D5
> - Aktif HIGH buzzer — D6 (GPIO12)
> - NodeMCU dahili LED — GPIO2/D4, active-low
> - WiFi reset: GPIO0 (dahili FLASH butonu), 5 sn basılı tut
>
> **Kütüphaneler:** U8g2, Adafruit BMP085, NTPClient, ArduinoJson, WiFiManager (tzapu), `board_build.filesystem = littlefs`
>
> **Özellikler:**
>
> 1. **WiFi:** `WiFiManager::autoConnect("OledSaat")` — şifresiz captive portal, 180s timeout, portal açılınca OLED'de ağ adı ve `192.168.4.1` göster
>
> 2. **Konum:** WiFi bağlandıktan sonra `http://ip-api.com/json?fields=status,lat,lon,timezone,city` ile otomatik enlem/boylam/timezone/şehir tespiti; LittleFS `/cfg.json`'a kaydet
>
> 3. **Namaz vakitleri:** Aladhan API — `https://api.aladhan.com/v1/timings/{epoch}?latitude={lat}&longitude={lng}&method=13&timezonestring={tz_url_encoded}` — `HTTPC_STRICT_FOLLOW_REDIRECTS`, `WiFiClientSecure` + `setInsecure()`, ArduinoJson filter ile yalnızca Fajr/Sunrise/Dhuhr/Asr/Maghrib/Isha parse et; günlük bir kez çek, `/cfg.json`'a önbellekle; gece yarısı sil
>
> 4. **NTP:** `pool.ntp.org`, UTC+3, 5 saniyede bir güncelle
>
> 5. **Ekran düzeni (saniyede bir güncelle):**
>    - Üst: `u8g2_font_logisoso20_tn` ile ortalanmış HH:MM:SS saat
>    - Orta satır: sol `Gün TT Ay`, sağ `XX.XC` sıcaklık — `u8g2_font_6x10_tr`
>    - Yatay çizgi
>    - 6 namaz vakti: sol ad, sağ saat; sıradaki vakit `drawRBox` ile ters video, içinde kalan süre ortalanmış (`Xs Ydk` veya `Ydk`)
>    - Köşe yuvarlak dış çerçeve `drawRFrame`
>
> 6. **Ezan alarmı:** Her namaz vakti gelince buzzer 5 sn HIGH, dahili LED 500ms aralıklı 5 sn blink; günlük bitmask ile tekrar tetikleme engeli
>
> 7. **WiFi sıfırlama:** GPIO0 LOW ≥ 2sn → ekranda geri sayım; ≥ 5sn → buzzer 500ms HIGH, `wm.resetSettings()`, LittleFS `/cfg.json` sil, `ESP.restart()`
>
> **config.h:** `UTC_OFFSET_SEC`, `BMP_SDA=D7`, `BMP_SCL=D5`, `WIFI_RESET_BTN=0`, `WIFI_RESET_HOLD_MS=5000`, `BUZZER_PIN=D6`

---

## Notlar

- Pasif buzzer kullanılıyorsa `digitalWrite` yerine `tone(BUZZER_PIN, 1000)` / `noTone()` kullanın
- Farklı şehirde kullanmak için FLASH butonuna 5 sn basarak WiFi'yi sıfırlayın; yeniden bağlanınca konum otomatik güncellenir
- API her gece güncellenir; cihazı sürekli açık bırakabilirsiniz
