#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <time.h>
#include <sys/time.h>
#include <vector>
#include <algorithm>

#include "board_pins.h"
#include "config.h"
#include "ST7305_U8g2.h"
#include "adc_bsp.h"
#include "shtc3.h"
#include "pcf85063.h"

// =============================================================================
// Data Structures (myBus online / MUNICOM.premium / R&G PLUS Onboard Telemetry)
// =============================================================================
static ST7305_U8g2 display(PIN_RLCD_SCK, PIN_RLCD_MOSI, PIN_RLCD_DC, PIN_RLCD_CS, PIN_RLCD_RST);
static U8G2 *u8g2 = nullptr;
static WebServer server(80);
static SemaphoreHandle_t dataMutex = nullptr;

struct TransitDeparture {
    String route;       // e.g. "8", "16", "19", "0"
    String direction;   // ASCII-normalized for U8g2, e.g. "BUGAJ", "NOWOWIEJSKA"
    String dir_utf8;    // Original UTF-8 for WebUI
    String time_str;    // e.g. "7 min", "<1 min", "17:28"
    int sec_left = 0;   // Seconds until departure ('s' attribute)
    int fleet_nb = 0;   // R&G PLUS onboard computer vehicle fleet number ('nb')
    bool is_gps = false;// 'veh' == "T" or 'th' == "" (live GPS telemetry from bus)
    bool low_floor = false; // 'vuw' contains 'N'
};

struct StopBoardData {
    int stop_id = 0;
    String stop_name = "";
    String stop_name_utf8 = "";
    String server_time = "--:--";
    String day_desc = "ROZKLAD";
    String dispatcher_msg = "";
    String status = "Waiting";
    std::vector<TransitDeparture> deps;
};

struct FavStop {
    int id;
    String label;
};

// Pre-configured default Starachowice (27-200) stops in ZEC Starachowice myBus system
static FavStop favStops[FAV_STOPS_COUNT] = {
    {493, "Radomska / Urzad Miasta 02"},
    {8,   "Radomska / Urzad Miasta 01"},
    {515, "Armii Krajowej / Centrum 02"},
    {89,  "Armii Krajowej / Centrum 01"},
    {52,  "Kolejowa / Wierzbnik - Dworzec 01"}
};

static String cfgCity = DEFAULT_CITY_NAME;
static String cfgBaseUrl = DEFAULT_MYBUS_BASE_URL;
static int cfgPollSec = DEFAULT_POLL_SEC;
static int activeStopIdx = 0;
static int activeView = 0; // 0: Single Stop SDIP Board (6 rows), 1: Dual-Stop Split Board

static StopBoardData primaryBoard;
static StopBoardData secondaryBoard;

static bool wifiConnected = false;
static String wifiIp = "0.0.0.0";
static bool rtcOk = false;
static bool shtc3Ok = false;
static float roomTemp = 0.0f;
static float roomHumi = 0.0f;
static float batVoltage = 0.0f;
static int batPercent = 0;

static volatile bool fetchNowReq = true;
static volatile bool displayDirty = true;
static uint32_t lastSensorRead = 0;
static uint32_t lastBatRead = 0;

// Buttons
static bool lastKeyState = HIGH;
static bool lastBootState = HIGH;
static uint32_t keyPressMs = 0;
static uint32_t bootPressMs = 0;
static bool keyLongHandled = false;

// =============================================================================
// Polish UTF-8 -> ASCII Transliteration & XML Attribute Helpers
// =============================================================================
static String utf8ToAscii(const String &in) {
    String out;
    out.reserve(in.length());
    const uint8_t *s = (const uint8_t *)in.c_str();
    size_t n = in.length();
    for (size_t i = 0; i < n; ++i) {
        uint8_t c = s[i];
        if (c < 0x80) {
            out += (char)c;
        } else if (i + 1 < n) {
            uint8_t c2 = s[i + 1];
            if (c == 0xC3) {
                if (c2 == 0x93) { out += 'O'; i++; continue; } // Ó
                if (c2 == 0xB3) { out += 'o'; i++; continue; } // ó
            } else if (c == 0xC4) {
                if (c2 == 0x84) { out += 'A'; i++; continue; } // Ą
                if (c2 == 0x85) { out += 'a'; i++; continue; } // ą
                if (c2 == 0x86) { out += 'C'; i++; continue; } // Ć
                if (c2 == 0x87) { out += 'c'; i++; continue; } // ć
                if (c2 == 0x98) { out += 'E'; i++; continue; } // Ę
                if (c2 == 0x99) { out += 'e'; i++; continue; } // ę
            } else if (c == 0xC5) {
                if (c2 == 0x81) { out += 'L'; i++; continue; } // Ł
                if (c2 == 0x82) { out += 'l'; i++; continue; } // ł
                if (c2 == 0x83) { out += 'N'; i++; continue; } // Ń
                if (c2 == 0x84) { out += 'n'; i++; continue; } // ń
                if (c2 == 0x9A) { out += 'S'; i++; continue; } // Ś
                if (c2 == 0x9B) { out += 's'; i++; continue; } // ś
                if (c2 == 0xB9 || c2 == 0xBB) { out += 'Z'; i++; continue; } // Ź, Ż
                if (c2 == 0xBA || c2 == 0xBC) { out += 'z'; i++; continue; } // ź, ż
            }
        }
    }
    out.replace("&quot;", "\"");
    out.replace("&#243;", "o");
    out.replace("&amp;", "&");
    return out;
}

static String xmlAttr(const String &tag, const char *attrName) {
    String key = String(" ") + attrName + "=\"";
    int p = tag.indexOf(key);
    if (p < 0) {
        key = String("\t") + attrName + "=\"";
        p = tag.indexOf(key);
    }
    if (p < 0) return "";
    int v0 = p + key.length();
    int v1 = tag.indexOf('"', v0);
    if (v1 < 0) return "";
    return tag.substring(v0, v1);
}

static bool parseMyBusXml(const String &xml, int stopId, const String &fallbackLabel, StopBoardData &outBoard) {
    if (xml.indexOf("<Schedules") < 0 && xml.indexOf("<Stop") < 0) {
        return false;
    }

    StopBoardData b;
    b.stop_id = stopId;
    b.stop_name = fallbackLabel;
    b.stop_name_utf8 = fallbackLabel;
    b.status = "LIVE R&G";

    int schPos = xml.indexOf("<Schedules");
    if (schPos >= 0) {
        int schEnd = xml.indexOf('>', schPos);
        if (schEnd > schPos) {
            String t = xmlAttr(xml.substring(schPos, schEnd + 1), "time");
            if (!t.isEmpty()) b.server_time = t;
        }
    }

    int stPos = xml.indexOf("<Stop");
    if (stPos >= 0) {
        int stEnd = xml.indexOf('>', stPos);
        if (stEnd > stPos) {
            String stTag = xml.substring(stPos, stEnd + 1);
            String nm = xmlAttr(stTag, "name");
            if (!nm.isEmpty()) {
                b.stop_name_utf8 = nm;
                b.stop_name = utf8ToAscii(nm);
            }
            b.dispatcher_msg = utf8ToAscii(xmlAttr(stTag, "ds"));
            b.dispatcher_msg.trim();
        }
    }

    int dayPos = xml.indexOf("<Day");
    if (dayPos >= 0) {
        int dayEnd = xml.indexOf('>', dayPos);
        if (dayEnd > dayPos) {
            String d = utf8ToAscii(xmlAttr(xml.substring(dayPos, dayEnd + 1), "desc"));
            if (!d.isEmpty()) b.day_desc = d;
        }
    }

    // Iterate over <R nr="..." dir="..." vt="..." vuw="..."> blocks
    int pos = 0;
    while (true) {
        int rStart = xml.indexOf("<R ", pos);
        if (rStart < 0) break;
        int rTagEnd = xml.indexOf('>', rStart);
        int rClose = xml.indexOf("</R>", rTagEnd);
        if (rTagEnd < 0 || rClose < 0) break;

        String rTag = xml.substring(rStart, rTagEnd + 1);
        String routeNr = xmlAttr(rTag, "nr");
        routeNr.trim();
        String routeDirUtf8 = xmlAttr(rTag, "dir");
        routeDirUtf8.trim();
        String routeDirAscii = utf8ToAscii(routeDirUtf8);
        String vuw = xmlAttr(rTag, "vuw");
        bool isLowFloor = (vuw.indexOf('N') >= 0);

        int sPos = rTagEnd + 1;
        while (sPos < rClose) {
            int sStart = xml.indexOf("<S ", sPos);
            if (sStart < 0 || sStart >= rClose) break;
            int sEnd = xml.indexOf('>', sStart);
            if (sEnd < 0 || sEnd > rClose) break;

            String sTag = xml.substring(sStart, sEnd + 1);
            String th = xmlAttr(sTag, "th");
            String tm = xmlAttr(sTag, "tm");
            String tAttr = xmlAttr(sTag, "t");
            String sSec = xmlAttr(sTag, "s");
            String nbStr = xmlAttr(sTag, "nb");
            String vehStr = xmlAttr(sTag, "veh");
            String dirOverride = xmlAttr(sTag, "dir");

            TransitDeparture dep;
            dep.route = routeNr;
            dep.dir_utf8 = dirOverride.isEmpty() ? routeDirUtf8 : dirOverride;
            dep.direction = dirOverride.isEmpty() ? routeDirAscii : utf8ToAscii(dirOverride);
            dep.sec_left = sSec.toInt();
            dep.fleet_nb = nbStr.toInt();
            dep.is_gps = (vehStr == "T" || th.isEmpty());
            dep.low_floor = isLowFloor;

            if (th.isEmpty()) {
                if (dep.sec_left > 0 && dep.sec_left < 60) {
                    dep.time_str = "<1 min";
                } else {
                    dep.time_str = tm.isEmpty() ? tAttr : tm;
                }
            } else {
                dep.time_str = th + ":" + tm;
            }
            dep.time_str.trim();

            b.deps.push_back(dep);
            sPos = sEnd + 1;
        }

        pos = rClose + 4;
    }

    std::sort(b.deps.begin(), b.deps.end(), [](const TransitDeparture &a, const TransitDeparture &b) {
        return a.sec_left < b.sec_left;
    });
    if (b.deps.size() > MAX_DEPARTURES) {
        b.deps.resize(MAX_DEPARTURES);
    }

    outBoard = b;
    return true;
}

// =============================================================================
// Lifecycle, Config & Demo Generator
// =============================================================================
static void returnToLauncher() {
    Serial.println("[BOOT] Returning to MultiBoot Launcher...");
    if (u8g2) {
        u8g2->clearBuffer();
        u8g2->setDrawColor(1);
        u8g2->setFont(u8g2_font_helvB14_tr);
        u8g2->drawStr(40, 140, "Starting Launcher...");
        u8g2->sendBuffer();
    }
    const esp_partition_t *launcher = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL
    );
    if (launcher) {
        esp_ota_set_boot_partition(launcher);
        delay(200);
        ESP.restart();
    }
}

static bool loadSharedWifi(String &ssid, String &pass) {
    const char *ns[] = {"radio", "wifi"};
    Preferences p;
    for (int i = 0; i < 2; i++) {
        p.begin(ns[i], true);
        String s = p.getString("ssid", "");
        String pw = p.getString("pass", "");
        p.end();
        s.trim();
        if (s.length() > 0 && s != "YOUR_WIFI_SSID") {
            ssid = s;
            pass = pw;
            return true;
        }
    }
    return false;
}

static void loadTransitConfig() {
    Preferences p;
    p.begin("transit", true);
    cfgCity = p.getString("city", DEFAULT_CITY_NAME);
    cfgBaseUrl = p.getString("url", DEFAULT_MYBUS_BASE_URL);
    cfgPollSec = constrain(p.getInt("poll_s", DEFAULT_POLL_SEC), 10, 180);
    activeStopIdx = constrain(p.getInt("stop_idx", 0), 0, FAV_STOPS_COUNT - 1);
    activeView = constrain(p.getInt("view", 0), 0, 1);

    for (int i = 0; i < FAV_STOPS_COUNT; ++i) {
        char kId[12], kLb[12];
        snprintf(kId, sizeof(kId), "s%d_id", i);
        snprintf(kLb, sizeof(kLb), "s%d_lb", i);
        int id = p.getInt(kId, favStops[i].id);
        String lb = p.getString(kLb, favStops[i].label);
        if (id > 0) favStops[i].id = id;
        if (!lb.isEmpty()) favStops[i].label = lb;
    }
    p.end();

    if (cfgCity.isEmpty()) cfgCity = DEFAULT_CITY_NAME;
    if (cfgBaseUrl.isEmpty()) cfgBaseUrl = DEFAULT_MYBUS_BASE_URL;
    while (cfgBaseUrl.endsWith("/")) cfgBaseUrl.remove(cfgBaseUrl.length() - 1);
}

static void saveStateToNvs() {
    Preferences p;
    p.begin("transit", false);
    p.putInt("stop_idx", activeStopIdx);
    p.putInt("view", activeView);
    p.end();
}

static void injectDemoData() {
    static const char *DEMO_XML_1 =
        "<Schedules time=\"17:05\"><Stop name=\"Radomska / Urząd Miasta 02\" id=\"493\" ds=\"ZEC Starachowice: Bezplatna komunikacja miejska\">"
        "<Day type=\"CZ\" desc=\"DNI ROBOCZE\">"
        "<R nr=\" 8\" dir=\"BUGAJ\" vt=\"A\" vuw=\"N\"><S th=\"\" tm=\"2 min\" t=\"2 min\" m=\"2\" s=\"115\" id=\"173\" nb=\"05\" veh=\"T\" /></R>"
        "<R nr=\"16\" dir=\"NOWOWIEJSKA\" vt=\"A\" vuw=\"N\"><S th=\"\" tm=\"5 min\" t=\"5 min\" m=\"2\" s=\"310\" id=\"867\" nb=\"07\" veh=\"T\" /></R>"
        "<R nr=\"19\" dir=\"BUGAJ\" vt=\"A\" vuw=\"N\"><S th=\"\" tm=\"14 min\" t=\"14 min\" m=\"2\" s=\"845\" id=\"212\" nb=\"11\" veh=\"T\" /></R>"
        "<R nr=\" 0\" dir=\"BUGAJ\" vt=\"A\" vuw=\"\"><S th=\"17\" tm=\"28\" t=\"17:28\" m=\"3\" s=\"1380\" id=\"53\" nb=\"0\" veh=\"N\" /></R>"
        "<R nr=\" 3\" dir=\"POLUDNIOWA\" vt=\"A\" vuw=\"N\"><S th=\"17\" tm=\"36\" t=\"17:36\" m=\"3\" s=\"1860\" id=\"112\" nb=\"0\" veh=\"N\" /></R>"
        "<R nr=\" 2\" dir=\"BUGAJ\" vt=\"A\" vuw=\"\"><S th=\"17\" tm=\"44\" t=\"17:44\" m=\"3\" s=\"2340\" id=\"83\" nb=\"0\" veh=\"N\" /></R>"
        "</Day></Stop></Schedules>";

    static const char *DEMO_XML_2 =
        "<Schedules time=\"17:05\"><Stop name=\"Radomska / Urząd Miasta 01\" id=\"8\" ds=\"\">"
        "<Day type=\"CZ\" desc=\"DNI ROBOCZE\">"
        "<R nr=\" 0\" dir=\"MICHAŁÓW\" vt=\"A\" vuw=\"N\"><S th=\"\" tm=\"4 min\" t=\"4 min\" m=\"2\" s=\"240\" id=\"54\" nb=\"14\" veh=\"T\" /></R>"
        "<R nr=\"16\" dir=\"BOJOWNIKÓW\" vt=\"A\" vuw=\"N\"><S th=\"\" tm=\"11 min\" t=\"11 min\" m=\"2\" s=\"660\" id=\"200\" nb=\"09\" veh=\"T\" /></R>"
        "<R nr=\" 3\" dir=\"ST. DOLNE\" vt=\"A\" vuw=\"\"><S th=\"17\" tm=\"25\" t=\"17:25\" m=\"3\" s=\"1200\" id=\"111\" nb=\"0\" veh=\"N\" /></R>"
        "<R nr=\" 2\" dir=\"ORŁOWO\" vt=\"A\" vuw=\"\"><S th=\"17\" tm=\"32\" t=\"17:32\" m=\"3\" s=\"1620\" id=\"82\" nb=\"0\" veh=\"N\" /></R>"
        "</Day></Stop></Schedules>";

    StopBoardData b1, b2;
    parseMyBusXml(DEMO_XML_1, favStops[activeStopIdx].id, favStops[activeStopIdx].label, b1);
    int nextIdx = (activeStopIdx + 1) % FAV_STOPS_COUNT;
    parseMyBusXml(DEMO_XML_2, favStops[nextIdx].id, favStops[nextIdx].label, b2);
    b1.status = "DEMO R&G";
    b2.status = "DEMO R&G";

    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        primaryBoard = b1;
        secondaryBoard = b2;
        xSemaphoreGive(dataMutex);
    }
    displayDirty = true;
    Serial.println("[DEMO] Populated Starachowice R&G PLUS demo departure board.");
}

// =============================================================================
// Core 0 Network Worker (MUNICOM.premium / myBus online HTTP XML Polling)
// =============================================================================
static bool fetchStopXml(int stopId, const String &fallbackLabel, StopBoardData &outBoard) {
    HTTPClient http;
    http.setTimeout(6000);
    http.setUserAgent("myBusOnline");

    String url = cfgBaseUrl + "/Home/GetTimetableReal?busStopId=" + String(stopId);
    if (!http.begin(url)) return false;

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[MYBUS] Stop %d HTTP %d\n", stopId, code);
        http.end();
        return false;
    }

    String xml = http.getString();
    http.end();

    return parseMyBusXml(xml, stopId, fallbackLabel, outBoard);
}

static void netWorkerTask(void *arg) {
    uint32_t lastPollMs = 0;
    while (true) {
        if (wifiConnected && WiFi.status() == WL_CONNECTED) {
            uint32_t now = millis();
            if (fetchNowReq || (lastPollMs == 0) || (now - lastPollMs >= (uint32_t)cfgPollSec * 1000UL)) {
                fetchNowReq = false;
                int idx1 = activeStopIdx;
                int idx2 = (activeStopIdx + 1) % FAV_STOPS_COUNT;

                StopBoardData b1;
                if (fetchStopXml(favStops[idx1].id, favStops[idx1].label, b1)) {
                    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                        primaryBoard = b1;
                        xSemaphoreGive(dataMutex);
                    }
                    Serial.printf("[MYBUS] Stop [%d] '%s': %u departures (Server time %s)\n",
                                  b1.stop_id, b1.stop_name.c_str(), (unsigned)b1.deps.size(), b1.server_time.c_str());
                }

                if (activeView == 1) {
                    StopBoardData b2;
                    if (fetchStopXml(favStops[idx2].id, favStops[idx2].label, b2)) {
                        if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                            secondaryBoard = b2;
                            xSemaphoreGive(dataMutex);
                        }
                    }
                }

                displayDirty = true;
                lastPollMs = millis();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

// =============================================================================
// Display Renderers (400x300 1-bit ST7305)
// =============================================================================
static void drawRightAligned(int rx, int y, const char *s) {
    u8g2->drawStr(rx - u8g2->getStrWidth(s), y, s);
}

static void drawHeaderFooter(const StopBoardData &b) {
    // Top Header Bar (0..22)
    u8g2->setDrawColor(1);
    u8g2->drawBox(0, 0, RLCD_WIDTH, 22);
    u8g2->setDrawColor(0);
    u8g2->setFont(u8g2_font_helvB08_tr);

    char leftHdr[48];
    snprintf(leftHdr, sizeof(leftHdr), "MYBUS R&G | %.22s", utf8ToAscii(cfgCity).c_str());
    u8g2->drawStr(6, 15, leftHdr);

    char rightHdr[44];
    snprintf(rightHdr, sizeof(rightHdr), "%.12s | %s | %d%%",
             b.day_desc.c_str(), b.server_time.c_str(), batPercent);
    u8g2->setFont(u8g2_font_6x10_tr);
    drawRightAligned(RLCD_WIDTH - 6, 15, rightHdr);
    u8g2->setDrawColor(1);

    // Bottom Footer Bar (278..300)
    u8g2->drawBox(0, 278, RLCD_WIDTH, 22);
    u8g2->setDrawColor(0);
    u8g2->setFont(u8g2_font_6x10_tr);
    u8g2->drawStr(6, 293, activeView == 0 ? "[KEY] Dual-Stop | Hold:Exit" : "[KEY] Full Board | Hold:Exit");

    char footR[36];
    snprintf(footR, sizeof(footR), "[BOOT] Stop %d/%d (#%d)", activeStopIdx + 1, FAV_STOPS_COUNT, favStops[activeStopIdx].id);
    drawRightAligned(RLCD_WIDTH - 6, 293, footR);
    u8g2->setDrawColor(1);
}

static void renderViewSingleStop(const StopBoardData &b) {
    drawHeaderFooter(b);

    // Stop Name Banner (y = 24..46)
    u8g2->drawFrame(4, 24, 392, 22);
    u8g2->setFont(u8g2_font_helvB10_tr);
    String stopTitle = b.stop_name.isEmpty() ? utf8ToAscii(favStops[activeStopIdx].label) : b.stop_name;
    stopTitle.toUpperCase();
    if (stopTitle.length() > 32) stopTitle = stopTitle.substring(0, 32);
    u8g2->drawStr(10, 40, stopTitle.c_str());

    // Status pill on right of banner
    u8g2->setFont(u8g2_font_5x8_tr);
    char badge[24];
    snprintf(badge, sizeof(badge), "[%s #%d]", b.status.c_str(), b.stop_id);
    drawRightAligned(390, 38, badge);

    // Column Header Strip (y = 48..62)
    u8g2->drawBox(4, 48, 392, 14);
    u8g2->setDrawColor(0);
    u8g2->setFont(u8g2_font_5x8_tr);
    u8g2->drawStr(8,   58, "LINIA");
    u8g2->drawStr(48,  58, "KIERUNEK DOCELOWY");
    u8g2->drawStr(228, 58, "AUTOKOMPUTER R&G");
    drawRightAligned(390, 58, "ODJAZD");
    u8g2->setDrawColor(1);

    if (b.deps.empty()) {
        u8g2->drawFrame(4, 64, 392, 186);
        u8g2->setFont(u8g2_font_helvB12_tr);
        u8g2->drawStr(26, 130, "Brak nadchodzacych kursow na tablicy");
        u8g2->setFont(u8g2_font_6x10_tr);
        u8g2->drawStr(26, 155, "Nacisnij [BOOT] aby zmienic przystanek w Starachowicach");
        u8g2->drawStr(26, 175, "lub wyslij komende DEMO przez port szeregowy USB.");
    } else {
        // 6 Departure Rows (y = 64..248, rowH = 31)
        const int rowH = 31;
        for (size_t i = 0; i < b.deps.size() && i < 6; ++i) {
            const auto &d = b.deps[i];
            int ry = 64 + (int)i * rowH;

            // Route Number Box (x = 6..40)
            if (d.is_gps) {
                u8g2->drawBox(6, ry + 3, 34, 24);
                u8g2->setDrawColor(0);
            } else {
                u8g2->drawFrame(6, ry + 3, 34, 24);
                u8g2->setDrawColor(1);
            }
            u8g2->setFont(u8g2_font_helvB12_tr);
            int rw = u8g2->getStrWidth(d.route.c_str());
            u8g2->drawStr(6 + (34 - rw) / 2, ry + 21, d.route.c_str());
            u8g2->setDrawColor(1);

            // Direction Name (x = 48..222)
            u8g2->setFont(u8g2_font_helvB10_tr);
            String dirTxt = d.direction;
            if (dirTxt.length() > 18) dirTxt = dirTxt.substring(0, 18);
            u8g2->drawStr(48, ry + 20, dirTxt.c_str());

            // R&G Onboard Telemetry Badge (x = 228..318)
            u8g2->setFont(u8g2_font_6x10_tr);
            char rgBuf[24];
            if (d.is_gps) {
                if (d.fleet_nb > 0) {
                    snprintf(rgBuf, sizeof(rgBuf), "GPS #%02d%s", d.fleet_nb, d.low_floor ? " [N]" : "");
                } else {
                    snprintf(rgBuf, sizeof(rgBuf), "GPS LIVE%s", d.low_floor ? " [N]" : "");
                }
                u8g2->drawFrame(226, ry + 6, 86, 18);
                u8g2->drawStr(231, ry + 19, rgBuf);
            } else {
                int mins = max(1, d.sec_left / 60);
                if (mins < 120) {
                    snprintf(rgBuf, sizeof(rgBuf), "PLAN (~%dm)", mins);
                } else {
                    snprintf(rgBuf, sizeof(rgBuf), "ROZKLAD%s", d.low_floor ? " [N]" : "");
                }
                u8g2->drawStr(228, ry + 19, rgBuf);
            }

            // Departure Countdown / Clock (x = 318..392)
            bool urgent = (d.sec_left > 0 && d.sec_left <= 180) || (d.time_str.indexOf("<1") >= 0);
            if (urgent) {
                u8g2->drawBox(318, ry + 4, 76, 22);
                u8g2->setDrawColor(0);
            }
            u8g2->setFont(u8g2_font_helvB12_tr);
            drawRightAligned(390, ry + 21, d.time_str.c_str());
            u8g2->setDrawColor(1);

            u8g2->drawHLine(4, ry + rowH - 1, 392);
        }
    }

    // Bottom Status & Climate Bar (y = 252..275)
    u8g2->drawFrame(4, 252, 392, 23);
    u8g2->setFont(u8g2_font_6x10_tr);
    char botLine[68];
    if (!b.dispatcher_msg.isEmpty()) {
        snprintf(botLine, sizeof(botLine), "KOMUNIKAT: %.52s", b.dispatcher_msg.c_str());
    } else if (shtc3Ok) {
        snprintf(botLine, sizeof(botLine), "Pokoj: %.1fC %.0f%%RH | [N]=Niskopodlogowy | IP: %s",
                 roomTemp, roomHumi, wifiIp.c_str());
    } else {
        snprintf(botLine, sizeof(botLine), "ZEC Starachowice myBus | WebUI: http://%s/", wifiIp.c_str());
    }
    u8g2->drawStr(10, 267, botLine);
}

static void renderHalfStopBlock(int yTop, const StopBoardData &b, const FavStop &fs) {
    u8g2->drawFrame(4, yTop, 392, 122);
    u8g2->drawBox(4, yTop, 392, 16);
    u8g2->setDrawColor(0);
    u8g2->setFont(u8g2_font_6x10_tr);
    String title = b.stop_name.isEmpty() ? utf8ToAscii(fs.label) : b.stop_name;
    title.toUpperCase();
    char hdr[56];
    snprintf(hdr, sizeof(hdr), "[#%d] %.36s", fs.id, title.c_str());
    u8g2->drawStr(8, yTop + 12, hdr);
    drawRightAligned(392, yTop + 12, b.status.c_str());
    u8g2->setDrawColor(1);

    if (b.deps.empty()) {
        u8g2->drawStr(14, yTop + 65, "Brak kursow / Ladowanie danych...");
        return;
    }

    for (size_t i = 0; i < b.deps.size() && i < 4; ++i) {
        const auto &d = b.deps[i];
        int ry = yTop + 18 + (int)i * 25;

        if (d.is_gps) {
            u8g2->drawBox(8, ry + 2, 28, 19);
            u8g2->setDrawColor(0);
        } else {
            u8g2->drawFrame(8, ry + 2, 28, 19);
            u8g2->setDrawColor(1);
        }
        u8g2->setFont(u8g2_font_helvB10_tr);
        int rw = u8g2->getStrWidth(d.route.c_str());
        u8g2->drawStr(8 + (28 - rw) / 2, ry + 16, d.route.c_str());
        u8g2->setDrawColor(1);

        u8g2->drawStr(42, ry + 16, d.direction.substring(0, 17).c_str());

        u8g2->setFont(u8g2_font_6x10_tr);
        char badge[24];
        if (d.is_gps) {
            snprintf(badge, sizeof(badge), "GPS #%02d%s", d.fleet_nb, d.low_floor ? " N" : "");
        } else {
            snprintf(badge, sizeof(badge), "PLAN");
        }
        u8g2->drawStr(230, ry + 15, badge);

        u8g2->setFont(u8g2_font_helvB10_tr);
        drawRightAligned(388, ry + 16, d.time_str.c_str());
        if (i < 3) u8g2->drawHLine(8, ry + 23, 384);
    }
}

static void renderViewDualStop(const StopBoardData &b1, const StopBoardData &b2) {
    drawHeaderFooter(b1);
    int idx1 = activeStopIdx;
    int idx2 = (activeStopIdx + 1) % FAV_STOPS_COUNT;
    renderHalfStopBlock(25,  b1, favStops[idx1]);
    renderHalfStopBlock(151, b2, favStops[idx2]);
}

static void updateDisplay() {
    if (!u8g2) return;
    StopBoardData b1, b2;
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        b1 = primaryBoard;
        b2 = secondaryBoard;
        xSemaphoreGive(dataMutex);
    }

    u8g2->clearBuffer();
    if (activeView == 0) renderViewSingleStop(b1);
    else renderViewDualStop(b1, b2);
    u8g2->sendBuffer();
    displayDirty = false;
}

// =============================================================================
// WebUI & Serial Commands
// =============================================================================
static void setupWebServer() {
    server.on("/", HTTP_GET, []() {
        StopBoardData b1;
        if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
            b1 = primaryBoard;
            xSemaphoreGive(dataMutex);
        }

        String html = "<!DOCTYPE html><html lang='pl'><head><meta charset='utf-8'>";
        html += "<meta name='viewport' content='width=device-width,initial-scale=1'>";
        html += "<title>Tablica Odjazdów myBus R&amp;G | " + cfgCity + "</title>";
        html += "<style>body{font-family:system-ui,sans-serif;background:#0b1020;color:#f1f5f9;margin:0;padding:18px;}";
        html += ".card{max-width:680px;margin:0 auto 16px;background:#131b2e;border:1px solid #26314d;border-radius:12px;padding:18px;}";
        html += "input,select,button,.btn{width:100%;padding:9px;margin:5px 0 10px;border-radius:8px;border:1px solid #334155;background:#090d16;color:#fff;box-sizing:border-box;}";
        html += "button,.btn{background:#0284c7;border:0;font-weight:600;cursor:pointer;text-align:center;text-decoration:none;display:inline-block;}";
        html += "table{width:100%;border-collapse:collapse;font-size:14px;margin-top:8px;}th,td{padding:8px;border-bottom:1px solid #26314d;text-align:left;}";
        html += ".gps{background:#065f46;color:#6ee7b7;padding:2px 7px;border-radius:6px;font-size:12px;font-weight:700;}</style></head><body>";

        html += "<div class='card'><h2>&#128652; Tablica Odjazdów myBus / R&amp;G PLUS (" + cfgCity + ")</h2>";
        html += "<p>Aktywny przystanek: <strong>" + (b1.stop_name_utf8.isEmpty() ? favStops[activeStopIdx].label : b1.stop_name_utf8) + " [ID " + String(favStops[activeStopIdx].id) + "]</strong> | Czas serwera: <strong>" + b1.server_time + "</strong></p>";
        html += "<table><tr><th>Linia</th><th>Kierunek</th><th>Telemetria R&amp;G</th><th>Odjazd</th></tr>";
        for (const auto &d : b1.deps) {
            html += "<tr><td><strong>" + d.route + "</strong></td><td>" + d.dir_utf8 + "</td><td>";
            if (d.is_gps) html += "<span class='gps'>GPS #" + String(d.fleet_nb) + (d.low_floor ? " [N]" : "") + "</span>";
            else html += "Rozkładowy";
            html += "</td><td><strong>" + d.time_str + "</strong></td></tr>";
        }
        if (b1.deps.empty()) html += "<tr><td colspan='4'>Brak odjazdów w najbliższym oknie czasowym.</td></tr>";
        html += "</table><br><a class='btn' href='/launcher'>Powrót do MultiBoot Launchera</a></div>";

        html += "<div class='card'><h3>Konfiguracja Miasta (MUNICOM.premium / myBus) i Przystanków</h3>";
        html += "<form method='POST' action='/save'>";
        html += "<label>Miasto / Operator:</label><input name='city' value='" + cfgCity + "'>";
        html += "<label>Serwer myBus online (URL bez ukośnika na końcu):</label>";
        html += "<input name='url' list='presets' value='" + cfgBaseUrl + "'>";
        html += "<datalist id='presets'>";
        html += "<option value='http://rozklad-jazdy.zecstar.pl'>Starachowice 27-200 (ZEC Starachowice)</option>";
        html += "<option value='http://sip.ztm.kielce.pl'>Kielce (ZTM)</option>";
        html += "<option value='http://mapa.mks-mielec.pl'>Mielec (MKS)</option>";
        html += "<option value='http://www.mybus.mzk.stalowa-wola.pl'>Stalowa Wola (MZK)</option>";
        html += "<option value='http://rozklad.mks-krosno.pl'>Krosno (MKS)</option>";
        html += "<option value='http://sip.ztm.lublin.eu'>Lublin (ZTM)</option>";
        html += "<option value='http://sip.zdzit.olsztyn.eu'>Olsztyn (ZDZiT)</option>";
        html += "</datalist>";
        html += "<label>Aktywny slot przystanku (1..5):</label><select name='active_idx'>";
        for (int i = 0; i < FAV_STOPS_COUNT; ++i) {
            html += "<option value='" + String(i) + "'" + (i == activeStopIdx ? " selected" : "") + ">Slot " + String(i + 1) + ": " + favStops[i].label + " (#" + String(favStops[i].id) + ")</option>";
        }
        html += "</select>";
        for (int i = 0; i < FAV_STOPS_COUNT; ++i) {
            html += "<div style='display:grid;grid-template-columns:110px 1fr;gap:8px;'>";
            html += "<input name='s" + String(i) + "_id' type='number' value='" + String(favStops[i].id) + "' placeholder='ID'>";
            html += "<input name='s" + String(i) + "_lb' value='" + favStops[i].label + "' placeholder='Nazwa przystanku'>";
            html += "</div>";
        }
        html += "<button type='submit'>Zapisz i Odśwież Tablicę</button></form></div></body></html>";
        server.send(200, "text/html", html);
    });

    server.on("/save", HTTP_POST, []() {
        if (server.hasArg("city")) cfgCity = server.arg("city");
        if (server.hasArg("url")) {
            cfgBaseUrl = server.arg("url");
            cfgBaseUrl.trim();
            while (cfgBaseUrl.endsWith("/")) cfgBaseUrl.remove(cfgBaseUrl.length() - 1);
        }
        if (server.hasArg("active_idx")) {
            activeStopIdx = constrain(server.arg("active_idx").toInt(), 0, FAV_STOPS_COUNT - 1);
        }
        Preferences p;
        p.begin("transit", false);
        p.putString("city", cfgCity);
        p.putString("url", cfgBaseUrl);
        p.putInt("stop_idx", activeStopIdx);
        for (int i = 0; i < FAV_STOPS_COUNT; ++i) {
            String kId = "s" + String(i) + "_id";
            String kLb = "s" + String(i) + "_lb";
            if (server.hasArg(kId)) favStops[i].id = server.arg(kId).toInt();
            if (server.hasArg(kLb)) favStops[i].label = server.arg(kLb);
            p.putInt(kId.c_str(), favStops[i].id);
            p.putString(kLb.c_str(), favStops[i].label);
        }
        p.end();
        fetchNowReq = true;
        displayDirty = true;
        server.sendHeader("Location", "/");
        server.send(302, "text/plain", "");
    });

    server.on("/api/status", HTTP_GET, []() {
        JsonDocument doc;
        doc["city"] = cfgCity;
        doc["url"] = cfgBaseUrl;
        doc["stop_idx"] = activeStopIdx;
        doc["stop_id"] = favStops[activeStopIdx].id;
        doc["stop_name"] = primaryBoard.stop_name;
        doc["server_time"] = primaryBoard.server_time;
        doc["departures"] = (int)primaryBoard.deps.size();
        doc["view"] = activeView;
        doc["bat_pct"] = batPercent;
        String out;
        serializeJson(doc, out);
        server.send(200, "application/json", out);
    });

    server.on("/launcher", HTTP_GET, []() {
        server.send(200, "text/plain", "Returning to MultiBoot Launcher...");
        delay(150);
        returnToLauncher();
    });

    server.begin();
}

static void handleSerialCommands() {
    if (!Serial.available()) return;
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line.isEmpty()) return;

    Serial.printf("[COMMAND] %s\n", line.c_str());
    if (line == "STATUS") {
        Serial.printf("Status: TRANSIT_READY | View: %d | City: %s | Stop[%d]: #%d (%s) | Deps: %u | ServerTime: %s\n",
                      activeView, cfgCity.c_str(), activeStopIdx, favStops[activeStopIdx].id,
                      primaryBoard.stop_name.c_str(), (unsigned)primaryBoard.deps.size(), primaryBoard.server_time.c_str());
        for (size_t i = 0; i < primaryBoard.deps.size() && i < 6; ++i) {
            const auto &d = primaryBoard.deps[i];
            Serial.printf("  [%u] Line %-3s -> %-18s | %-8s | %s (nb=%d, s=%ds)\n",
                          (unsigned)i, d.route.c_str(), d.direction.c_str(), d.time_str.c_str(),
                          d.is_gps ? "GPS_R&G" : "PLAN", d.fleet_nb, d.sec_left);
        }
    } else if (line.startsWith("VIEW ")) {
        activeView = constrain(line.substring(5).toInt(), 0, 1);
        saveStateToNvs();
        fetchNowReq = true;
        displayDirty = true;
        Serial.printf("[TRANSIT] View switched to %d\n", activeView);
    } else if (line == "NEXT" || line == "STOP") {
        activeStopIdx = (activeStopIdx + 1) % FAV_STOPS_COUNT;
        saveStateToNvs();
        fetchNowReq = true;
        displayDirty = true;
        Serial.printf("[TRANSIT] Active stop switched to [%d] #%d (%s)\n",
                      activeStopIdx, favStops[activeStopIdx].id, favStops[activeStopIdx].label.c_str());
    } else if (line == "FETCH") {
        fetchNowReq = true;
        Serial.println("[TRANSIT] Manual refresh queued.");
    } else if (line == "DEMO") {
        injectDemoData();
    } else if (line == "LAUNCHER") {
        returnToLauncher();
    }
}

// =============================================================================
// Setup & Loop
// =============================================================================
void setup() {
    Serial.setRxBufferSize(4096);
    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 800)) delay(10);

    Serial.println("\n=======================================================");
    Serial.println("  Waveshare ESP32-S3 RLCD 4.2\" myBus R&G Transit Board");
    Serial.println("=======================================================");

    const esp_partition_t *launcher = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    if (launcher) {
        esp_ota_set_boot_partition(launcher);
        Serial.printf("[BOOT] Next boot armed to Launcher (%s)\n", launcher->label);
    }

    pinMode(PIN_PA_ENABLE, OUTPUT);
    digitalWrite(PIN_PA_ENABLE, LOW);
    pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
    pinMode(PIN_BTN_KEY, INPUT_PULLUP);

    dataMutex = xSemaphoreCreateMutex();
    loadTransitConfig();
    primaryBoard.stop_id = favStops[activeStopIdx].id;
    primaryBoard.stop_name = favStops[activeStopIdx].label;

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
    display.begin(0, U8G2_R1);
    u8g2 = display.getU8g2();

    Adc_PortInit();
    batVoltage = Adc_GetBatteryVoltage();
    batPercent = Adc_GetBatteryLevel(batVoltage);

    shtc3Ok = shtc3_init();
    if (shtc3Ok) shtc3_read(&roomTemp, &roomHumi);

    rtcOk = pcf85063_init();
    if (rtcOk) {
        struct tm rt;
        if (pcf85063_read_time(&rt) && rt.tm_year >= 124) {
            time_t t = mktime(&rt);
            struct timeval tv = { .tv_sec = t, .tv_usec = 0 };
            settimeofday(&tv, NULL);
        }
    }

    u8g2->clearBuffer();
    u8g2->setDrawColor(1);
    u8g2->setFont(u8g2_font_helvB14_tr);
    u8g2->drawStr(28, 120, "MYBUS R&G TRANSIT BOARD");
    u8g2->setFont(u8g2_font_6x10_tr);
    u8g2->drawStr(28, 148, ("Connecting: " + utf8ToAscii(cfgCity) + "...").c_str());
    u8g2->sendBuffer();

    String ssid, pass;
    if (loadSharedWifi(ssid, pass)) {
        Serial.printf("[WIFI] Connecting to '%s'...\n", ssid.c_str());
        WiFi.mode(WIFI_STA);
        WiFi.begin(ssid.c_str(), pass.c_str());
        uint32_t wt = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - wt < WIFI_CONNECT_TIMEOUT_MS)) delay(150);
    }
    if (WiFi.status() == WL_CONNECTED) {
        wifiConnected = true;
        wifiIp = WiFi.localIP().toString();
        Serial.printf("[WIFI] Connected! IP: %s\n", wifiIp.c_str());
    } else {
        WiFi.mode(WIFI_AP);
        WiFi.softAP(SOFTAP_SSID, SOFTAP_PASS);
        wifiIp = WiFi.softAPIP().toString();
        primaryBoard.status = "OFFLINE";
        Serial.printf("[WIFI] Fallback AP: %s (IP: %s)\n", SOFTAP_SSID, wifiIp.c_str());
    }

    setupWebServer();
    xTaskCreatePinnedToCore(netWorkerTask, "transit_net", 8192, NULL, 1, NULL, 0);
    updateDisplay();
    Serial.println("[OK] Transit Board ready!");
}

void loop() {
    uint32_t now = millis();
    server.handleClient();
    handleSerialCommands();

    bool keyNow = digitalRead(PIN_BTN_KEY);
    if (keyNow == LOW && lastKeyState == HIGH) {
        keyPressMs = now;
        keyLongHandled = false;
    } else if (keyNow == LOW && lastKeyState == LOW) {
        if (!keyLongHandled && (now - keyPressMs >= 1800)) {
            keyLongHandled = true;
            returnToLauncher();
        }
    } else if (keyNow == HIGH && lastKeyState == LOW) {
        if (!keyLongHandled && (now - keyPressMs >= 35)) {
            activeView = (activeView + 1) % 2;
            saveStateToNvs();
            fetchNowReq = true;
            displayDirty = true;
        }
    }
    lastKeyState = keyNow;

    bool bootNow = digitalRead(PIN_BTN_BOOT);
    if (bootNow == LOW && lastBootState == HIGH) {
        bootPressMs = now;
    } else if (bootNow == HIGH && lastBootState == LOW) {
        if (now - bootPressMs >= 35) {
            activeStopIdx = (activeStopIdx + 1) % FAV_STOPS_COUNT;
            saveStateToNvs();
            fetchNowReq = true;
            displayDirty = true;
        }
    }
    lastBootState = bootNow;

    if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
        lastSensorRead = now;
        if (shtc3Ok) shtc3_read(&roomTemp, &roomHumi);
    }
    if (now - lastBatRead >= BATTERY_INTERVAL_MS) {
        lastBatRead = now;
        float v = Adc_GetBatteryVoltage();
        if (v > 0.5f) {
            batVoltage = 0.85f * batVoltage + 0.15f * v;
            batPercent = Adc_GetBatteryLevel(batVoltage);
        }
    }

    if (displayDirty) {
        updateDisplay();
    }
    delay(15);
}
