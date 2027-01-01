#include <Arduino.h>
#include "beacon.h"

#include <ESP8266WiFi.h>

bool promiscEnabled = false;
String ssid = "1234567890qwertyuiopasdfghjkklzxcvbnm QWERTYUIOPASDFGHJKLZXCVBNM_";
unsigned long lastBeaconTime = 0;
const unsigned long BEACON_INTERVAL = 1;
uint8_t beaconPacket[128] = {0x80, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0xc0, 0x6c, 0x83, 0x51, 0xf7, 0x8f, 0x0f, 0x00, 0x00, 0x00, 0x64, 0x00, 0x01, 0x04, 0x00, 0x06, 0x72, 0x72, 0x72, 0x72, 0x72, 0x72, 0x01, 0x08, 0x82, 0x84, 0x8b, 0x96, 0x24, 0x30, 0x48, 0x6c, 0x03, 0x01, 0x04};

void setPromiscuous(bool enable)
{
    if (enable && !promiscEnabled)
    {
        wifi_set_opmode(STATION_MODE);
        wifi_promiscuous_enable(1);
        promiscEnabled = true;
    }
    else if (!enable && promiscEnabled)
    {
        wifi_promiscuous_enable(0);
        promiscEnabled = false;
    }
}

void sendBeacon(const String &ssid, uint8_t macSuffix)
{
    uint8_t f[300];
    int len = 0;
    uint8_t tx[6] = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, macSuffix};
    uint8_t bssid[6] = {0x06, 0xFA, 0xFB, 0xFC, 0xFD, macSuffix};

    f[len++] = 0x80;
    f[len++] = 0x00;
    f[len++] = 0x00;
    f[len++] = 0x00;
    for (int i = 0; i < 6; i++)
        f[len++] = 0xFF;
    for (int i = 0; i < 6; i++)
        f[len++] = tx[i];
    for (int i = 0; i < 6; i++)
        f[len++] = bssid[i];
    f[len++] = 0x00;
    f[len++] = 0x00;
    for (int i = 0; i < 8; i++)
        f[len++] = 0x00;
    f[len++] = 0x64;
    f[len++] = 0x00;
    f[len++] = 0x01;
    f[len++] = 0x04;
    f[len++] = 0x00;
    uint8_t sl = ssid.length();
    if (sl > 32)
        sl = 32;
    f[len++] = sl;
    memcpy(&f[len], ssid.c_str(), sl);
    len += sl;
    f[len++] = 0x01;
    f[len++] = 0x08;
    uint8_t rates[8] = {0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24};
    memcpy(&f[len], rates, 8);
    len += 8;
    f[len++] = 0x05;
    f[len++] = 0x04;
    f[len++] = 0x01;
    f[len++] = 0x00;
    f[len++] = macSuffix;
    f[len++] = 0x00;

    wifi_send_pkt_freedom(f, len, 0);
}

void handleBeaconSpamMode()
{
    if (millis() - lastBeaconTime < BEACON_INTERVAL)
        return;
    lastBeaconTime = millis();

    uint8_t ch = random(1, 12);
    wifi_set_channel(ch);
    for (int i = 10; i <= 21; i++)
        beaconPacket[i] = random(256);
    for (int i = 0; i < 6; i++)
        beaconPacket[38 + i] = ssid[random(ssid.length())];
    beaconPacket[56] = ch;

    for (int i = 0; i < 3; i++)
        wifi_send_pkt_freedom(beaconPacket, 57, 0);

    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));

    static unsigned long lastReport = 0;
    if (millis() - lastReport > 5000)
    {
        lastReport = millis();
        esp32Serial.println("BEACON:Active,Channel=" + String(ch));
    }
}