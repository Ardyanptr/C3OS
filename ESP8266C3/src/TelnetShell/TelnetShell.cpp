#include <Arduino.h>
#include "TelnetShell.h"

WiFiServer telnetServer(23);
WiFiClient telnetClient;
bool telnetActive = false;
bool routeToESP32 = false;

void handleTelnetShell()
{
    if (!telnetActive)
        return;

    if (telnetServer.hasClient())
    {
        if (!telnetClient || !telnetClient.connected())
        {
            if (telnetClient)
                telnetClient.stop();
            telnetClient = telnetServer.available();
            telnetClient.println("\r\n--- C3OS Remote Management Shell ---");
            telnetClient.print(routeToESP32 ? "ESP32-C3> " : "Shell> ");
        }
    }

    if (telnetClient && telnetClient.connected() && telnetClient.available())
    {
        String cmd = telnetClient.readStringUntil('\n');
        cmd.trim();
        if (cmd.length() == 0)
            return;

        if (cmd == "com esp32c3")
        {
            routeToESP32 = true;
            telnetClient.println("Bridge Mode");
        }
        else if (cmd == "com def")
        {
            routeToESP32 = false;
            telnetClient.println("System Mode");
        }
        else if (routeToESP32)
        {
            esp32Serial.print("tnet:");
            esp32Serial.println(cmd);
        }
        else if (cmd == "exit")
        {
            telnetClient.stop();
        }
        else if (cmd == "restart")
        {
            ESP.restart();
        }
        else if (cmd == "heap")
        {
            telnetClient.printf("Heap: %u\n", ESP.getFreeHeap());
        }

        telnetClient.print(routeToESP32 ? "ESP32-C3> " : "Shell> ");
    }
}