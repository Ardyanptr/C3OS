"""Exercise the real serial editor, dispatcher, storage policy and prompts on a host."""
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import subprocess
import os

ROOT = Path(__file__).resolve().parents[1]
FAKE = r"""
#pragma once
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <iostream>
static unsigned long uptime;
unsigned long millis(){return uptime;}
void delay(int ms){uptime+=ms; assert(uptime<50000);}
void esp_task_wdt_reset(){}
bool digitalRead(int){return true;}
constexpr int BUTTON_ACTION=3, u8g2_font_5x7_tr=1;
bool i2cMutex=false;
unsigned getCpuFrequencyMhz(){return 160;}
void setCpuFrequencyMhz(unsigned){}
void esp_deep_sleep_start(){assert(false);}
struct {void restart(){assert(false);}} ESP;
// Mount fails twice, then succeeds. Reject every unexpected storage mutation.
struct File {
 bool valid=false;
 operator bool()const{return valid;}
 bool isDirectory()const{return false;}
 const char* name()const{return "file";}
 size_t size()const{return 0;}
 void close(){}
 File openNextFile(){return {};}
 size_t read(uint8_t*,size_t){assert(false);return 0;}
 size_t write(uint8_t*,size_t){assert(false);return 0;}
};
struct {
 int mounts=0, writes=0;
 bool begin(bool format){assert(!format);return ++mounts>2;}
 void end(){}
 size_t totalBytes(){return 32768;}
 size_t usedBytes(){return 4096;}
 bool exists(const char*){return false;}
 File open(const char* path,const char* mode){
    assert(std::string(mode)=="r");
    assert(std::string(path)=="/recovery-data/file");
    return {true};
 }
 bool mkdir(const char* path){assert(std::string(path)=="/recovery-data"); ++writes; return true;}
 bool remove(const char*){assert(false);return false;}
 bool rename(const char*,const char*){assert(false);return false;}
} LittleFS;
namespace Prism {
struct Engine {
 static Engine& get(){static Engine engine;return engine;}
 bool ready(){return false;}
};
}
// The storage scenarios must never reach a digest or write operation.
struct mbedtls_sha256_context {};
void mbedtls_sha256_init(mbedtls_sha256_context*){assert(false);}
void mbedtls_sha256_free(mbedtls_sha256_context*){assert(false);}
int mbedtls_sha256_starts_ret(mbedtls_sha256_context*,int){assert(false);return -1;}
int mbedtls_sha256_update_ret(mbedtls_sha256_context*,uint8_t*,size_t){assert(false);return -1;}
int mbedtls_sha256_finish_ret(mbedtls_sha256_context*,uint8_t*){assert(false);return -1;}
namespace C3EC {bool online(){return false;}}
int getServiceCount(){return 0;}
struct {
 void clearBuffer(){} void setFont(int){} void setDrawColor(int){}
 void drawStr(int,int,const char*){} void sendBuffer(){} void setContrast(int){}
} display;
struct {
 void println(const char* s=""){std::cout<<s<<'\n';}
 void write(int c){std::cout<<char(c);}
 void print(const char* s){std::cout<<s;}
 void flush(){}
 int peek(){return std::cin.peek();}
 int read(){
    if(std::cin.peek()=='~'){std::cin.get();delay(12000);return -1;}
    return std::cin.get();
 }
 void printf(const char* fmt,...) {
   char text[512]; va_list ap; va_start(ap,fmt);
   vsnprintf(text,sizeof(text),fmt,ap); va_end(ap); std::cout<<text;
 }
} Serial;
"""
HARNESS = r"""
#include "Terminal.cpp"
#include "Storage.cpp"
namespace rcpm {
namespace C3NET { bool connected(){return false;} }
void closeNetwork(){}
bool prepareServices(){return false;}
bool finishServices(){return true;}
int hardware(Session&){assert(false);return 1;}
int systemCommands(Session&){assert(false);return 1;}
int subsystem(Session&){assert(false);return 1;}
int network(Session& s){
 assert(s.args.is("wifi connect"));
 if(s.args.has("ask-pass")){
    char secret[64]={};
    if(!s.prompt(secret,sizeof(secret),"Password")) return Cancelled;
    assert(!strcmp(secret,"test-only-value")); wipe(secret,sizeof(secret));
    assert(millis()-s.start>=12000);
    delay(s.args.timeout-2);
    assert(s.poll());
    if(s.args.timeout==100) assert(!s.poll() && s.interrupted==Timeout);
 }
 s.emit("TEST","quoted \"label\" and newline\n");
 return OK;
}
}
int main(){assert(runC3DOS()==ConsoleExit::Safe);assert(LittleFS.writes==1);}
"""

def main():
    with TemporaryDirectory() as work:
        d = Path(work)
        for name in ("config/config.h", "component/C3EC.h", "component/service.h",
                     "LittleFS.h", "esp_task_wdt.h", "esp_sleep.h", "mbedtls/sha256.h", "system16/prism/Prism.h"):
            path = d / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_text(FAKE if name=="config/config.h" else "", encoding="ascii")
        src = d / "console.cpp"
        src.write_text(HARNESS, encoding="ascii")
        exe = d / ("console.exe" if os.name=="nt" else "console")
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra",f"-I{d}",f"-I{ROOT/'src/system16/dos'}",
                        str(src),"-o",str(exe)],check=True)
        commands = [
            "wifi connect lab --pass test-only-value -j",
            "wifi connect lab --pass test-only-value --bad -j", # rejected before -j
            "wifi connect lab --ask-pass -j", "~test-only-value",
            "wifi connect lab --ask-pass -j -t 100", "~test-only-value",
            "wifi connect lab --ask-pass -j", "\x03",
            "history -j", "dir -j", "vm status -j", "ping gateway -j",
            "service stop watchdog -j", "boot --mode bad -j", "reboot --dry-run -j",
            "fs mount --readonly -j", "fs mount -j", "mkdir /recovery-data -j",
            "fs mount --writable -j","mkdir /recovery-data -j","rm /cfg/config -j",
            "rm /recovery-data/file --dry-run -j","rm /recovery-data/file -j","NO",
            "shutdown -j","NO","boot safe -j","YES"]
        result=subprocess.run([str(exe)],input="\n".join(commands)+"\n",text=True,
                              capture_output=True,timeout=10,check=True)
        assert "test-only-value" not in result.stdout
        rows=[json.loads(line) for line in result.stdout.splitlines() if line.startswith("{")]
        assert not any(x["tag"]=="HISTORY" for x in rows)
        assert [x["status"] for x in rows if x["tag"]=="STATUS"] == [0,0,5,4,0,3,3,3,3,2,0,3,0,1,0,0,1,0,4,4,0], result.stdout
        assert any(x.get("dry_run") for x in rows)
        print("PASS: serial redaction, valid JSON lines, disabled dependencies, mount failure, writes, cancellation, confirmation")

if __name__=="__main__":
    main()

