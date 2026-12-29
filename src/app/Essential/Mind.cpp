#include "config/config.h"
#include "component/vkeyboard.h"
#include "component/rp2040link.h"
#include "../../../../shared/C3MindMemory.h"
#include <atomic>
#include <memory>

extern void appHeartBeat();
namespace {
using namespace C3Mind;
std::atomic<uint32_t> uartReply{0};
uint8_t sequence = 0;
Memory memory;

uint32_t consult(Model& model, const Tokens& t, char* status) {
    uint32_t local = model.classify(t);
    String query;
    for (unsigned i=0; i<t.n; ++i) {
        if (i) query += ' ';
        query += t.word[i];
    }
    strcpy(status, "C3");
    if (query.length()>MaxText) return local;
    if (!++sequence) ++sequence;
    uartReply.store(0);
    Serial1.println(String("MIND1:")+sequence+":"+query);
    uint8_t frame[MaxText+2] = {Ask,sequence};
    memcpy(frame+2, query.c_str(), query.length());
    bool sent = RP2040Link::rp2040Send(frame,query.length()+2);
    bool gotRP = false;
    uint32_t rp=local, esp=local;
    for (int attempt=0; attempt<16; ++attempt) {
        delay(15);
        if (sent && !gotRP && attempt%3==0) {
            RP2040Link::BusLock guard;
            if (guard.held) {
                Wire.beginTransmission(RP2040_I2C_ADDR);
                Wire.write(Read);
                if (!Wire.endTransmission() && Wire.requestFrom(RP2040_I2C_ADDR,5)==5) {
                    uint8_t reply[5];
                    for (auto& b : reply) b=Wire.read();
                    if (reply[0]==Read && reply[1]==sequence) {
                        memcpy(&rp, reply+2, 3);
                        gotRP=true;
                        strcat(status," RP");
                    }
                }
            }
        }
        uint32_t packet=uartReply.load();
        if ((packet>>24)==sequence && (gotRP || !sent || attempt==15)) {
            esp=packet&0xffffff;
            strcat(status," 8266");
            break;
        }
    }
    return vote(local,rp,esp);
}

void ask(Model& model, const String& query, char* answer, char* status) {
    Tokens t;
    strcpy(status,"C3");
    if (!t.parse(query.c_str())) {
        strcpy(answer,"Maks 8 kata, 15 huruf per kata.");
    } else if (!strcmp(t.word[0],"ajar")) {
        strcpy(answer,memory.teach(t) ? "Fakta disimpan di RAM." :
               "Cek format atau memori penuh. Contoh: ajar rina ayah budi");
    } else if (!memory.answer(t,consult(model,t,status),answer,384)) {
        strcpy(answer,"Belum tahu. Coba ajar fakta atau ubah pertanyaan.");
    }
}
}

void receiveMind(const char* line) {
    char* end;
    unsigned long id=strtoul(line,&end,10);
    if (!id || id>255 || *end!=':') return;
    const char* start=end+1;
    unsigned long labels=strtoul(start,&end,10);
    if (start!=end && labels<=0xffffff && (!*end || !strcmp(end,"\r")))
        uartReply.store((id<<24)|labels);
}

void runMind() {
    std::unique_ptr<C3Mind::Model> model(new (std::nothrow) C3Mind::Model(31));
    char answer[384]="Coba: warna langit?   ajar rina ayah budi   siapa ayah rina?";
    char status[16]="Offline";
    if (!model) strcpy(answer,"RAM tidak cukup.");
    OneButton up(BUTTON_UP,true), down(BUTTON_DOWN,true), ok(BUTTON_OK,true);
    VirtualKeyboard keyboard(&display,&up,&down,&ok);
    unsigned offset=0;
    bool ready=false;
    for (;;) {
        appHeartBeat();
        esp_task_wdt_reset();
        display.clearBuffer();
        display.setDrawColor(1);
        display.setFont(u8g2_font_6x10_tr);
        display.drawStr(1,9,"C3 Mind");
        display.drawStr(58,9,status);
        display.drawHLine(0,12,128);
        for (unsigned i=0; i<4 && offset+i*21<strlen(answer); ++i) {
            char row[22]={};
            strncpy(row, answer+offset+i*21,21);
            display.drawStr(1,22+i*10,row);
        }
        display.drawStr(1,63,"OK:Tulis   A:Keluar");
        display.sendBuffer();
        bool a=!digitalRead(BUTTON_ACTION), enter=!digitalRead(BUTTON_OK);
        bool prev=!digitalRead(BUTTON_UP), next=!digitalRead(BUTTON_DOWN);
        if (ready) {
            if (a) return;
            if (next && offset+84<strlen(answer)) offset+=21;
            if (prev && offset) offset-=21;
            if (enter && model) {
                while (!digitalRead(BUTTON_OK)) { appHeartBeat(); delay(10); }
                String q=keyboard.run(appHeartBeat);
                if (q.length()) ask(*model,q,answer,status);
                offset=0;
            }
        }
        ready=!(a || enter || prev || next);
        delay(25);
    }
}
