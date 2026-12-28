// Exercise the actual master and slave with an in-memory I2C bus.
#include "../../C3RP2040/src/C3VM.cpp"
#include "../../C3RP2040/src/VMRuntime.cpp"
#include "../../C3RP2040/src/Controller.cpp"
#include "../src/component/C3EC.cpp"
namespace C3TPM { State state(){return State::Ready;} }
int main(){
    Controller::begin();
    C3EC::begin();
    assert(!C3EC::online());
    Wire.present=Wire.legacy=true;
    clockMs+=5000;
    C3EC::stage(EC::Stage::Desktop);
    assert(!C3EC::online());
    Wire.legacy=false;
    clockMs+=5000;
    C3EC::prismCount(2);
    C3EC::stage(EC::Stage::TPM);
    assert(C3EC::online() && Controller::host.last.running==2 && Controller::host.last.tpm==2);
    C3EC::stage(EC::Stage::Desktop);
    std::vector<uint8_t> a(65536),b(a.size());
    for(size_t i=0;i<a.size();++i)a[i]=(i*7)^0x36;
    assert(C3EC::write(0,a.data(),a.size()) && C3EC::read(0,b.data(),b.size()) && a==b);
    assert(!C3EC::write(EC::HistoryBase,a.data(),1));
    busy=true;
    assert(!C3EC::read(0,b.data(),1));
    busy=false;
    Wire.corrupt=true;
    assert(!C3EC::read(0,b.data(),1) && !C3EC::online());
    Wire.corrupt=false;
    clockMs+=5000;
    Controller::supervise();
    assert(Controller::timedOut);
    C3EC::stage(EC::Stage::Desktop);
    assert(C3EC::online() && !Controller::timedOut);
    C3EC::sleep(false);
    clockMs+=8000;
    Controller::supervise();
    assert(!Controller::timedOut);
    C3EC::wake();
    assert(Controller::host.last.stage==EC::Stage::Desktop);
    for(uint8_t op:{1,16,32,33,34,35,47,48})assert(!Controller::receive(&op,1));
    assert(!Controller::reply());
    puts("PASS: absent, legacy, 64 KiB, bus contention, CRC, reconnect, sleep, legacy commands");
}
