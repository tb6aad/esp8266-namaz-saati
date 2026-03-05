#include <Arduino.h>
#include <Wire.h>
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <U8g2lib.h>
#include <Adafruit_BMP085.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFiClient.h>
#include <WiFiManager.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "config.h"

// ─── OLED: SW I2C — SCL=D1  SDA=D2 ──────────────────────────────────────────
U8G2_SH1107_PIMORONI_128X128_F_SW_I2C oled(U8G2_R1, D1, D2, U8X8_PIN_NONE);

// ─── BMP180: Wire — SDA=D7  SCL=D5 ──────────────────────────────────────────
Adafruit_BMP085 bmp;

// ─── NTP ─────────────────────────────────────────────────────────────────────
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", UTC_OFFSET_SEC, 60000);

// ─── Konum (varsayılan: İstanbul) ────────────────────────────────────────────
float locLat  = 41.01f;
float locLng  = 28.97f;
char  locTz[40]   = "Europe/Istanbul";
char  locCity[40] = "Istanbul";

// ─── Namaz vakitleri ─────────────────────────────────────────────────────────
struct NamazVakti { char ad[8]; char saat[6]; };
NamazVakti vakitler[6] = {
    {"Imsak",  "--:--"}, {"Gunes",  "--:--"}, {"Ogle",   "--:--"},
    {"Ikindi", "--:--"}, {"Aksam",  "--:--"}, {"Yatsi",  "--:--"}
};
bool          vakitlerYuklendi = false;
unsigned long sonVakitGun      = 0;
static unsigned long lastApiAttempt = 0;

// ─── BMP ─────────────────────────────────────────────────────────────────────
bool  bmpOk    = false;
float sicaklik = 0;

static unsigned long lastSensorRead = 0;
static unsigned long lastDraw       = 0;

// ─── Buton ───────────────────────────────────────────────────────────────────
static unsigned long btnPressedAt = 0;

// ─── Ezan alarmı ─────────────────────────────────────────────────────────────
static bool          alertActive   = false;
static unsigned long alertStart    = 0;
static uint8_t       alertedMask   = 0;   // her namaz için 1 bit
static unsigned long alertGun      = 0;   // maskenin hangi güne ait olduğu
static unsigned long lastLedToggle = 0;
static bool          ledState      = false;

// ─── Türkçe gün / ay ─────────────────────────────────────────────────────────
const char* gunler[] = {"Paz","Pzt","Sal","Car","Per","Cum","Cmt"};
const char* aylar[]  = {"Oca","Sub","Mar","Nis","May","Haz",
                         "Tem","Agu","Eyl","Eki","Kas","Ara"};

// ─── Epoch → tarih ───────────────────────────────────────────────────────────
void epochToDate(unsigned long epoch, int& gun, int& ay, int& yil, int& hg) {
    unsigned long days = epoch / 86400UL;
    hg = (days + 4) % 7;
    int y = 1970;
    while (true) {
        bool leap = (y%4==0 && (y%100!=0 || y%400==0));
        int yd = leap ? 366 : 365;
        if ((unsigned long)yd > days) break;
        days -= yd; y++;
    }
    yil = y;
    int ayd[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (y%4==0 && (y%100!=0 || y%400==0)) ayd[1] = 29;
    int m = 0;
    while (days >= (unsigned long)ayd[m]) { days -= ayd[m]; m++; }
    ay = m+1; gun = days+1;
}

// ─── Timezone URL encode (/ → %2F) ───────────────────────────────────────────
static void tzEncode(const char* src, char* dst, size_t dstLen) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < dstLen; i++) {
        if (src[i] == '/' && j + 3 < dstLen) {
            dst[j++] = '%'; dst[j++] = '2'; dst[j++] = 'F';
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

// ─── LittleFS: Kaydet ────────────────────────────────────────────────────────
void saveConfig() {
    File f = LittleFS.open("/cfg.json", "w");
    if (!f) return;
    JsonDocument doc;
    doc["lat"]  = locLat;
    doc["lng"]  = locLng;
    doc["tz"]   = locTz;
    doc["city"] = locCity;
    if (vakitlerYuklendi) {
        JsonArray v = doc["v"].to<JsonArray>();
        for (int i = 0; i < 6; i++) v.add(vakitler[i].saat);
        doc["vgun"] = sonVakitGun;
    }
    serializeJson(doc, f);
    f.close();
    Serial.printf("[Cfg] Kaydedildi: %s %.4f,%.4f\n", locCity, locLat, locLng);
}

// ─── LittleFS: Yükle ─────────────────────────────────────────────────────────
void loadConfig() {
    File f = LittleFS.open("/cfg.json", "r");
    if (!f) { Serial.println("[Cfg] Dosya yok, varsayilan kullanilacak."); return; }
    JsonDocument doc;
    if (deserializeJson(doc, f) == DeserializationError::Ok) {
        locLat = doc["lat"] | 41.01f;
        locLng = doc["lng"] | 28.97f;
        strlcpy(locTz,   doc["tz"]   | "Europe/Istanbul", sizeof(locTz));
        strlcpy(locCity, doc["city"] | "Istanbul",        sizeof(locCity));
        if (doc["v"].is<JsonArray>() && doc["vgun"].as<unsigned long>() > 0) {
            int i = 0;
            for (const char* s : doc["v"].as<JsonArray>())
                if (i < 6 && s) { strlcpy(vakitler[i++].saat, s, 6); }
            sonVakitGun      = doc["vgun"].as<unsigned long>();
            vakitlerYuklendi = true;
        }
    }
    f.close();
    Serial.printf("[Cfg] Yuklendi: %s %.4f,%.4f vgun=%lu\n",
        locCity, locLat, locLng, sonVakitGun);
}

// ─── IP Geolocation (ip-api.com, HTTP, ücretsiz) ─────────────────────────────
bool detectLocation() {
    WiFiClient client;
    HTTPClient http;
    if (!http.begin(client,
            "http://ip-api.com/json?fields=status,lat,lon,timezone,city"))
        return false;
    bool ok = false;
    if (http.GET() == HTTP_CODE_OK) {
        JsonDocument doc;
        if (deserializeJson(doc, http.getStream()) == DeserializationError::Ok
            && strcmp(doc["status"] | "", "success") == 0) {
            locLat = doc["lat"].as<float>();
            locLng = doc["lon"].as<float>();
            strlcpy(locTz,   doc["timezone"] | "Europe/Istanbul", sizeof(locTz));
            strlcpy(locCity, doc["city"]     | "Istanbul",        sizeof(locCity));
            ok = true;
            Serial.printf("[Konum] %s %.4f,%.4f %s\n",
                locCity, locLat, locLng, locTz);
        }
    }
    http.end();
    return ok;
}

// ─── WiFiManager AP callback — OLED'de kurulum ekranı göster ─────────────────
void wifiApStarted(WiFiManager*) {
    oled.clearBuffer();
    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(4, 20, "WiFi Kurulum Modu");
    oled.drawHLine(2, 25, 124);
    oled.drawStr(4, 40, "AG: OledSaat");
    oled.drawHLine(2, 46, 124);
    oled.drawStr(4, 60, "Tarayici ac:");
    oled.drawStr(4, 74, "192.168.4.1");
    oled.drawRFrame(0, 0, 128, 128, 3);
    oled.sendBuffer();
    Serial.println("[WiFi] AP modu: OledSaat (sifresiz)");
}

// ─── WiFi Kurulum (WiFiManager captive portal) ────────────────────────────────
void setupWifi() {
    oled.clearBuffer();
    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(10, 55, "WiFi baglaniyor...");
    oled.drawRFrame(0, 0, 128, 128, 3);
    oled.sendBuffer();

    WiFiManager wm;
    wm.setAPCallback(wifiApStarted);
    wm.setConfigPortalTimeout(180);  // 3 dakika sonra yeniden başlat

    if (!wm.autoConnect("OledSaat")) {
        oled.clearBuffer();
        oled.setFont(u8g2_font_6x10_tr);
        oled.drawStr(10, 55, "Yeniden baslatiliyor");
        oled.drawRFrame(0, 0, 128, 128, 3);
        oled.sendBuffer();
        delay(2000);
        ESP.restart();
    }

    oled.clearBuffer();
    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(20, 50, "WiFi Baglandi!");
    oled.drawStr(8,  64, WiFi.localIP().toString().c_str());
    oled.drawRFrame(0, 0, 128, 128, 3);
    oled.sendBuffer();
    Serial.printf("[WiFi] IP: %s\n", WiFi.localIP().toString().c_str());
    delay(1500);
}

// ─── Namaz vakitlerini çek (Aladhan API, Diyanet metodu=13) ──────────────────
void namazVakitleriCek() {
    if (WiFi.status() != WL_CONNECTED) return;

    WiFiClientSecure client;
    client.setInsecure();

    char tzEnc[60];
    tzEncode(locTz, tzEnc, sizeof(tzEnc));

    char url[180];
    snprintf(url, sizeof(url),
        "https://api.aladhan.com/v1/timings/%lu"
        "?latitude=%.4f&longitude=%.4f&method=13&timezonestring=%s",
        timeClient.getEpochTime() - UTC_OFFSET_SEC, locLat, locLng, tzEnc);

    Serial.printf("[Namaz] %s\n", url);

    HTTPClient http;
    if (!http.begin(client, url)) return;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    int code = http.GET();
    Serial.printf("[Namaz] HTTP %d\n", code);

    if (code == HTTP_CODE_OK) {
        StaticJsonDocument<256> filter;
        filter["data"]["timings"]["Fajr"]    = true;
        filter["data"]["timings"]["Sunrise"] = true;
        filter["data"]["timings"]["Dhuhr"]   = true;
        filter["data"]["timings"]["Asr"]     = true;
        filter["data"]["timings"]["Maghrib"] = true;
        filter["data"]["timings"]["Isha"]    = true;

        StaticJsonDocument<256> doc;
        if (deserializeJson(doc, http.getStream(),
                DeserializationOption::Filter(filter)) == DeserializationError::Ok) {
            JsonObject t = doc["data"]["timings"];
            auto cp = [](const char* s, char* d) {
                if (!s) { strcpy(d, "--:--"); return; }
                strncpy(d, s, 5); d[5] = '\0';
            };
            cp(t["Fajr"],    vakitler[0].saat);
            cp(t["Sunrise"], vakitler[1].saat);
            cp(t["Dhuhr"],   vakitler[2].saat);
            cp(t["Asr"],     vakitler[3].saat);
            cp(t["Maghrib"], vakitler[4].saat);
            cp(t["Isha"],    vakitler[5].saat);
            vakitlerYuklendi = true;
            saveConfig();
            Serial.printf("[Namaz] %s %s %s %s %s %s\n",
                vakitler[0].saat, vakitler[1].saat, vakitler[2].saat,
                vakitler[3].saat, vakitler[4].saat, vakitler[5].saat);
        } else {
            Serial.println("[Namaz] JSON parse hatasi");
        }
    } else {
        Serial.printf("[Namaz] HTTP hata: %d\n", code);
    }
    http.end();
}

// ─── Sonraki namaz vakti ──────────────────────────────────────────────────────
int saatDakika(const char* s) {
    if (s[0] == '-') return 9999;
    return (s[0]-'0')*600 + (s[1]-'0')*60 + (s[3]-'0')*10 + (s[4]-'0');
}

int sonrakiVakit() {
    int simdi = timeClient.getHours() * 60 + timeClient.getMinutes();
    for (int i = 0; i < 6; i++)
        if (saatDakika(vakitler[i].saat) > simdi) return i;
    return 0;
}

// ─── Namaz vakti ezan alarmı kontrolü ────────────────────────────────────────
void checkPrayerAlert() {
    if (!vakitlerYuklendi) return;
    unsigned long bugunGun = timeClient.getEpochTime() / 86400UL;
    if (bugunGun != alertGun) { alertedMask = 0; alertGun = bugunGun; }

    int simdi = timeClient.getHours() * 60 + timeClient.getMinutes();
    for (int i = 0; i < 6; i++) {
        if (alertedMask & (1 << i)) continue;
        if (saatDakika(vakitler[i].saat) == simdi) {
            alertedMask |= (1 << i);
            alertActive  = true;
            alertStart   = millis();
            lastLedToggle = millis();
            digitalWrite(BUZZER_PIN, HIGH);
            digitalWrite(LED_BUILTIN, LOW);   // active-low → aç
            ledState = true;
            Serial.printf("[Alert] %s vakti!\n", vakitler[i].ad);
            break;
        }
    }
}

// ─── Ekran çizimi ─────────────────────────────────────────────────────────────
void drawScreen() {
    unsigned long epoch = timeClient.getEpochTime();
    int gun, ay, yil, hg;
    epochToDate(epoch, gun, ay, yil, hg);

    char timeBuf[9];
    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d",
             timeClient.getHours(), timeClient.getMinutes(), timeClient.getSeconds());

    char dateBuf[16];
    snprintf(dateBuf, sizeof(dateBuf), "%s %02d %s", gunler[hg], gun, aylar[ay-1]);

    char tempBuf[10];
    if (bmpOk) snprintf(tempBuf, sizeof(tempBuf), "%.1fC", sicaklik);
    else        snprintf(tempBuf, sizeof(tempBuf), "--C");

    int sonraki = vakitlerYuklendi ? sonrakiVakit() : -1;

    oled.clearBuffer();

    oled.setFont(u8g2_font_logisoso20_tn);
    int tw = oled.getStrWidth(timeBuf);
    oled.drawStr((128 - tw) / 2, 24, timeBuf);

    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(4, 34, dateBuf);
    int dw = oled.getStrWidth(tempBuf);
    oled.drawStr(124 - dw, 34, tempBuf);

    oled.drawHLine(2, 38, 124);

    for (int i = 0; i < 6; i++) {
        int y = 50 + i * 14;
        if (i == sonraki) {
            oled.setDrawColor(1);
            oled.drawRBox(2, y - 10, 124, 13, 2);
            oled.setDrawColor(0);

            int kalanDak = saatDakika(vakitler[i].saat)
                           - (timeClient.getHours() * 60 + timeClient.getMinutes());
            if (kalanDak <= 0) kalanDak += 1440;
            char kalan[10];
            if (kalanDak >= 60)
                snprintf(kalan, sizeof(kalan), "%ds%ddk", kalanDak / 60, kalanDak % 60);
            else
                snprintf(kalan, sizeof(kalan), "%ddk", kalanDak);
            int kw = oled.getStrWidth(kalan);
            oled.drawStr((128 - kw) / 2, y, kalan);
        } else {
            oled.setDrawColor(1);
        }
        oled.drawStr(6, y, vakitler[i].ad);
        int vw = oled.getStrWidth(vakitler[i].saat);
        oled.drawStr(122 - vw, y, vakitler[i].saat);
        oled.setDrawColor(1);
    }

    oled.drawRFrame(0, 0, 128, 128, 3);
    oled.sendBuffer();
}

// ─── SETUP ────────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);

    pinMode(WIFI_RESET_BTN, INPUT);  // GPIO0 — NodeMCU FLASH butonu
    pinMode(BUZZER_PIN, OUTPUT);  digitalWrite(BUZZER_PIN, LOW);
    pinMode(LED_BUILTIN, OUTPUT); digitalWrite(LED_BUILTIN, HIGH); // active-low → kapalı

    oled.begin();

    Wire.begin(BMP_SDA, BMP_SCL);
    bmpOk = bmp.begin();
    Serial.printf("[BMP180] %s\n", bmpOk ? "Hazir." : "Bulunamadi!");

    // LittleFS: önbelleklenmiş konum + vakitler
    if (!LittleFS.begin()) { LittleFS.format(); LittleFS.begin(); }
    loadConfig();

    // WiFi (gerekirse captive portal açar)
    setupWifi();

    // NTP
    timeClient.begin();
    timeClient.update();

    // Önbellekteki vakitler bugüne ait mi?
    unsigned long bugunGun = timeClient.getEpochTime() / 86400UL;
    if (vakitlerYuklendi && sonVakitGun != bugunGun) {
        vakitlerYuklendi = false;
        Serial.println("[Namaz] Onceki gun onbellegi temizlendi.");
    }

    // Konum otomatik tespit (ISP üzerinden)
    detectLocation();

    // Namaz vakitleri
    if (!vakitlerYuklendi) {
        namazVakitleriCek();
        sonVakitGun = bugunGun;
    } else {
        saveConfig();  // yeni konum bilgisini mevcut vakitlerle birlikte kaydet
    }

    if (bmpOk) sicaklik = bmp.readTemperature();
    drawScreen();
}

// ─── LOOP ─────────────────────────────────────────────────────────────────────
void loop() {
    unsigned long now = millis();

    // ── FLASH butonu: 5 sn basılı → WiFi sıfırla ─────────────────────────────
    if (digitalRead(WIFI_RESET_BTN) == LOW) {
        if (btnPressedAt == 0) btnPressedAt = now;
        unsigned long held = now - btnPressedAt;

        if (held >= 2000 && held < WIFI_RESET_HOLD_MS) {
            // 2-5 sn arası: geri sayım göster
            int kalan = (int)((WIFI_RESET_HOLD_MS - held) / 1000) + 1;
            oled.clearBuffer();
            oled.setFont(u8g2_font_6x10_tr);
            oled.drawStr(10, 45, "WiFi Sifirlanıyor...");
            char buf[16];
            snprintf(buf, sizeof(buf), "%d saniye...", kalan);
            int bw = oled.getStrWidth(buf);
            oled.drawStr((128 - bw) / 2, 65, buf);
            oled.drawRFrame(0, 0, 128, 128, 3);
            oled.sendBuffer();

        } else if (held >= WIFI_RESET_HOLD_MS) {
            // 5 sn doldu → bip + WiFi + config sil, yeniden başlat
            digitalWrite(BUZZER_PIN, HIGH);
            delay(500);
            digitalWrite(BUZZER_PIN, LOW);
            Serial.println("[WiFi] Sifirlanıyor...");
            WiFiManager wm;
            wm.resetSettings();
            LittleFS.remove("/cfg.json");

            oled.clearBuffer();
            oled.setFont(u8g2_font_6x10_tr);
            oled.drawStr(20, 50, "WiFi Sifirlandı!");
            oled.drawStr(10, 65, "Yeniden baslatılıyor");
            oled.drawRFrame(0, 0, 128, 128, 3);
            oled.sendBuffer();
            delay(1500);
            ESP.restart();
        }
    } else {
        btnPressedAt = 0;
    }

    // ── Ezan alarmı: aktifse buzzer + LED yönet ──────────────────────────────
    if (alertActive) {
        if (now - alertStart >= 5000) {
            alertActive = false;
            digitalWrite(BUZZER_PIN, LOW);
            digitalWrite(LED_BUILTIN, HIGH);  // kapat
            ledState = false;
        } else if (now - lastLedToggle >= 500) {
            lastLedToggle = now;
            ledState = !ledState;
            digitalWrite(LED_BUILTIN, ledState ? LOW : HIGH);
        }
    }

    // ── Sensörler + NTP: 5 saniyede bir ──────────────────────────────────────
    if (now - lastSensorRead >= 5000) {
        lastSensorRead = now;
        if (WiFi.status() == WL_CONNECTED) timeClient.update();
        if (bmpOk) sicaklik = bmp.readTemperature();
        checkPrayerAlert();
    }

    // ── Namaz vakitleri ───────────────────────────────────────────────────────
    if (!vakitlerYuklendi) {
        if (now - lastApiAttempt >= 30000) {
            lastApiAttempt = now;
            namazVakitleriCek();
        }
    } else {
        unsigned long bugunGun = timeClient.getEpochTime() / 86400UL;
        if (bugunGun != sonVakitGun) {
            namazVakitleriCek();
            if (vakitlerYuklendi) sonVakitGun = bugunGun;
        }
    }

    // ── Ekran: saniyede bir (buton geri sayımı sırasında atla) ───────────────
    if (now - lastDraw >= 1000 && btnPressedAt == 0) {
        lastDraw = now;
        drawScreen();
    }
}
