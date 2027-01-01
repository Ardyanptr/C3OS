#include "../../shared/C3ECProtocol.h"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace EC;

int main(){
    Supervisor s;
    Report r;
    assert(!s.timeout(10000));
    r.session=0x12345678;
    r.stage=Stage::Services;
    seal(r);
    assert(s.accept(r,100));
    assert(!s.timeout(3600));
    assert(s.timeout(3601));
    assert(s.accept(r,30200) && s.bootSlow(30200));
    r.stage=Stage::Desktop;
    assert(!s.accept(r,30300));
    assert(s.last.stage==Stage::Services);
    seal(r);
    assert(s.accept(r,30400) && !s.bootSlow(30400));
    for(Stage stage : {Stage::LightSleep,Stage::DeepSleep}){
        r.stage=stage;
        seal(r);
        assert(s.accept(r,30500));
        assert(!s.timeout(70000));
    }
    r.stage=Stage::Init;
    for(int i=1;i<=3;++i){
        r.session=i;
        seal(r);
        assert(s.accept(r,70000+i*1000));
        assert(s.loop==(i==3));
    }
    assert(s.accept(r,132000) && !s.loop);
    assert(s.accept(r,0xfffffff0u) && !s.timeout(500) && s.timeout(4000));
    std::vector<uint8_t> ram(Capacity,0);
    Request q{};
    Reply reply;
    unsigned passed=0;
    for(auto start : {0u,PrismBase,Scratch}){
        uint32_t end=start==0?PrismBase:start==PrismBase?HistoryBase:Capacity;
        for(uint32_t p=start;p<end;){
            q.offset=p;
            q.length=(end-p)<Payload?end-p:Payload;
            q.op=Put;
            ++q.seq;
            for(int j=0;j<q.length;j++)q.data[j]=(p+j)*17;
            seal(q);
            assert(process(ram.data(),q,reply) && valid(reply));
            q.op=Get;
            seal(q);
            assert(process(ram.data(),q,reply) && valid(reply));
            assert(reply.seq==q.seq && !memcmp(q.data,reply.data,q.length));
            p+=q.length;
            passed+=q.length;
        }
    }
    assert(passed==Capacity-HistorySize);
    auto snapshot=ram;
    for(uint32_t offset:{HistoryBase-1,HistoryBase,Scratch-1,Capacity-1,Capacity,UINT32_MAX}){
        q.op=Put;q.length=12;q.offset=offset;seal(q);
        assert(!process(ram.data(),q,reply));
    }
    q.offset=0;q.length=13;seal(q);assert(!process(ram.data(),q,reply));
    q.length=0;seal(q);assert(!process(ram.data(),q,reply));
    q.length=12;seal(q);
    for(size_t bit=0;bit<8*sizeof(q);++bit){
        Request bad=q;
        ((uint8_t*)&bad)[bit/8]^=1<<(bit%8);
        assert(!process(ram.data(),bad,reply));
    }
    assert(ram==snapshot);
    printf("PASS: %u cache bytes, %u bit errors, boot, sleep, wrap and timeout\n",passed,(unsigned)sizeof(q)*8);
}
