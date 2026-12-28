#include "Commands.h"

#include <esp_task_wdt.h>
#include <WiFi.h>

#include "config/config.h"

namespace C3DOS {

// "deploy" - hosts a tiny guess-the-number game server over WiFi

struct DeploySession {
    String gameName;
    String hostname;
    int port = 80;
    bool isAP = false;
    IPAddress localIP;
};

// "[  12s] message" style log line used by the deploy flow.
static void deployLog(const String& message) {
    Serial.print("  [");
    Serial.print(millis() / 1000);
    Serial.print("s] ");
    Serial.println(message);
}

// Parses "deploy <name> [port]". Returns false when the arguments are invalid
// (the usage message has already been printed in that case).
static bool parseDeployArgs(const String& input, DeploySession& session) {
    String rest = input.substring(7);  // strip the leading "deploy "
    rest.trim();

    int spaceIdx = rest.indexOf(' ');

    if (spaceIdx < 0) {
        session.gameName = rest;
    } else {
        String portStr = rest.substring(spaceIdx + 1);
        portStr.trim();
        session.gameName = rest.substring(0, spaceIdx);

        if (portStr.length() > 0) {
            session.port = portStr.toInt();
        }
    }

    if (session.gameName.length() == 0) {
        Serial.println("Usage: deploy <deployment_name> [port]");
        Serial.println("Example: deploy example 8080");
        return false;
    }

    if (session.port <= 0 || session.port > 65535) {
        Serial.println("ERROR: Invalid port number (1-65535)");
        return false;
    }

    session.hostname = "C3OS-" + session.gameName;
    return true;
}

static void showDeployStartScreen(const DeploySession& session) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, 10, "Deploying Game...");
    display.drawStr(0, 25, ("Game: " + session.gameName).c_str());
    display.drawStr(0, 40, ("Port: " + String(session.port)).c_str());
    display.sendBuffer();
}

// Steps [1/5] and [2/5]: join (or create) a network and set the hostname.
static void deployConnect(DeploySession& session) {
    Serial.print("\n[1/5] Checking WiFi connectivity... ");
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\n  WiFi not connected. Starting AP mode...");
        WiFi.mode(WIFI_AP);
        WiFi.softAP(("C3OS-" + session.gameName).c_str(), NULL, 1, 0, 1);
        Serial.println("  AP started! Connect WiFi to C3OS-" + session.gameName);
    } else {
        Serial.println("CONNECTED");
    }

    session.isAP = (WiFi.status() != WL_CONNECTED);
    session.localIP = session.isAP ? WiFi.softAPIP() : WiFi.localIP();

    Serial.print("  IP: ");
    Serial.println(session.localIP);
    if (!session.isAP) {
        Serial.print("  SSID: ");
        Serial.println(WiFi.SSID());
        Serial.print("  RSSI: ");
        Serial.print(WiFi.RSSI());
        Serial.println(" dBm");
    }

    Serial.print("\n[2/5] Setting hostname... ");
    if (!session.isAP) {
        WiFi.setHostname(session.hostname.c_str());
    }
    Serial.println(session.hostname);
}

// Step [3/5]: probe public resolvers and report the fastest one.
static void deployTestMirrors() {
    Serial.println("\n[3/5] Testing mirrors...");

    const char* mirrorIPs[] = {"8.8.8.8", "1.1.1.1", "208.67.222.222", "9.9.9.9"};
    const char* mirrorNames[] = {"Google", "Cloudflare", "OpenDNS", "Quad9"};
    const int mirrorCount = 4;

    int best = 99999;
    int bestIdx = -1;
    int losses = 0;

    for (int i = 0; i < mirrorCount; i++) {
        Serial.print("  ");
        Serial.print(mirrorNames[i]);
        Serial.print(" (");
        Serial.print(mirrorIPs[i]);
        Serial.print(")... ");

        IPAddress pingIP;
        pingIP.fromString(mirrorIPs[i]);

        WiFiClient c;
        unsigned long start = micros();
        bool ok = c.connect(pingIP, 53, 1000);
        unsigned long elapsed = micros() - start;

        if (ok) {
            c.stop();
            int ms = elapsed / 1000;
            Serial.print(ms);
            Serial.println(" ms");
            if (ms < best) {
                best = ms;
                bestIdx = i;
            }
        } else {
            Serial.println("TIMEOUT");
            losses++;
        }
    }

    int lossPct = (losses * 100) / mirrorCount;
    Serial.print("  Packet loss: ");
    Serial.print(lossPct);
    Serial.println("%");

    if (bestIdx >= 0) {
        Serial.print("  Fastest: ");
        Serial.print(mirrorNames[bestIdx]);
        Serial.print(" (");
        Serial.print(best);
        Serial.println(" ms)");
    }
}

// Step [4/5]: single TCP round-trip to check general connectivity.
static void deployTestPacketTransfer() {
    Serial.println("\n[4/5] Packet transfer check...");

    WiFiClient tc;
    unsigned long t0 = micros();
    if (tc.connect("8.8.8.8", 53, 2000)) {
        tc.stop();
        unsigned long rtt = (micros() - t0) / 1000;
        Serial.print("  RTT: ");
        Serial.print(rtt);
        Serial.println(" ms");
        Serial.println("  Status: OK");
    } else {
        Serial.println("  Status: WARNING (limited connectivity)");
    }
}

// Steps [3/5] + [4/5], skipped entirely when running as an access point.
static void deployRunDiagnostics(const DeploySession& session) {
    if (session.isAP) {
        Serial.println("\n[3/5] AP mode - skipping mirror tests");
        Serial.println("[4/5] AP mode - skipping packet transfer test");
        return;
    }

    deployTestMirrors();
    deployTestPacketTransfer();
}

static void deployPrintSummary(const DeploySession& session) {
    Serial.println("\n========================================");
    Serial.println("  DEPLOYMENT COMPLETE!");
    Serial.println("========================================");
    Serial.print("  Game     : ");
    Serial.println(session.gameName);
    Serial.print("  Address  : ");
    Serial.print(session.localIP);
    Serial.print(":");
    Serial.println(session.port);
    Serial.print("  Hostname : ");
    Serial.println(session.hostname);
    Serial.print("  Mode     : ");
    Serial.println(session.isAP ? "AP (hotspot)" : "STA (WiFi)");
    Serial.println("  Status   : RUNNING");
    Serial.println("----------------------------------------");
    Serial.print("  Connect  : telnet ");
    Serial.print(session.localIP);
    Serial.print(" ");
    Serial.println(session.port);
    Serial.println("========================================\n");
}

static void showDeployOnlineScreen(const DeploySession& session) {
    display.clearBuffer();
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(0, 8, "GAME SERVER ONLINE");
    display.drawHLine(0, 10, 128);
    display.drawStr(0, 20, ("Game: " + session.gameName).c_str());
    display.drawStr(0, 30, (session.localIP.toString() + ":" + String(session.port)).c_str());
    display.drawStr(0, 40, ("Host: " + session.hostname).c_str());
    display.drawStr(0, 55, "Type 'stop' to quit");
    display.sendBuffer();
}

// Accept loop: up to 5 telnet clients play "guess 1-100".
// Stops on the OK button or "stop"/"exit"/"terminate" typed over serial.
static void runDeployServer(WiFiServer& server, const DeploySession& session) {
    int secret = esp_random() % 100 + 1;
    WiFiClient clients[5];
    int nclients = 0;
    bool running = true;
    unsigned long lastLog = 0;

    while (running) {
        esp_task_wdt_reset();

        WiFiClient newc = server.available();
        if (newc) {
            if (nclients < 5) {
                clients[nclients] = newc;
                clients[nclients].println("=== " + session.gameName + " on C3OS ===");
                clients[nclients].println("Guess number 1-100. Type 'guess <n>' or 'quit'");
                nclients++;
                deployLog("[CONNECT] Players: " + String(nclients));
            } else {
                newc.println("Server full (max 5)");
                newc.stop();
            }
        }

        for (int i = 0; i < nclients; i++) {
            if (clients[i] && clients[i].connected()) {
                if (clients[i].available()) {
                    String cmd = clients[i].readStringUntil('\n');
                    cmd.trim();

                    if (cmd == "quit") {
                        clients[i].println("Goodbye!");
                        clients[i].stop();
                        deployLog("[DISCONNECT] Player left (" + String(nclients - 1) + " remain)");
                    } else if (cmd.startsWith("guess ")) {
                        int g = cmd.substring(6).toInt();
                        deployLog("Player guessed: " + String(g));

                        if (g == secret) {
                            clients[i].println("CORRECT! New number chosen.");
                            secret = esp_random() % 100 + 1;
                        } else if (g < secret) {
                            clients[i].println("Higher!");
                        } else {
                            clients[i].println("Lower!");
                        }
                    } else {
                        clients[i].println("Commands: guess <n>, quit");
                    }
                }
            } else {
                // Drop the disconnected client and shift the rest down.
                for (int j = i; j < nclients - 1; j++) {
                    clients[j] = clients[j + 1];
                }
                nclients--;
                i--;
            }
        }

        if (millis() - lastLog > 10000) {
            lastLog = millis();
            deployLog("Server: " + String(nclients) + " active connections");

            Serial.println();
            deployLog("Server: Heap: " + String(ESP.getFreeHeap()) + " bytes");
        }

        btnOK.tick();
        if (digitalRead(BUTTON_OK) == LOW) {
            Serial.println("\n  [TERMINATE] OK button pressed, stopping server...");
            running = false;
        }

        if (Serial.available()) {
            String sc = Serial.readStringUntil('\n');
            sc.trim();
            if (sc.equalsIgnoreCase("stop") || sc.equalsIgnoreCase("exit") ||
                sc.equalsIgnoreCase("terminate")) {
                running = false;
            }
        }

        delay(10);
    }

    server.close();
    for (int i = 0; i < nclients; i++) {
        if (clients[i]) clients[i].stop();
    }
    deployLog("Server stopped.");
}

void handleDeploy(const String& inputBuffer) {
    DeploySession session;
    if (!parseDeployArgs(inputBuffer, session)) return;

    Serial.println("\n=== C3OS EVVR DEPLOYMENT ===");
    Serial.println("================================");
    Serial.print("Game: ");
    Serial.println(session.gameName);

    showDeployStartScreen(session);

    deployConnect(session);
    deployRunDiagnostics(session);

    Serial.println("\n[5/5] Launching server...");
    WiFiServer server(session.port);
    server.begin();

    deployPrintSummary(session);
    showDeployOnlineScreen(session);

    runDeployServer(server, session);
}

}  // namespace C3DOS
