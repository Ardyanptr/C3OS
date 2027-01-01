#pragma once
#include <Arduino.h>
#include "Controller.h"
struct SlavePort {
    std::vector<uint8_t> response;
    void write(const uint8_t* p,size_t n){response.assign(p,p+n);}
};
inline SlavePort Wire1;
struct MasterPort {
    uint32_t hz=800000, maxHz=400000;
    uint32_t getClock(){return hz;}
    void setClock(uint32_t value){hz=value;}
    bool present=false,legacy=false,corrupt=false;
    std::vector<uint8_t> sent;
    unsigned index=0;
    void beginTransmission(uint8_t address){assert(address==0x42);sent.clear();}
    size_t write(const uint8_t* p,size_t n){sent.assign(p,p+n);return n;}
    int endTransmission(){
        if(!present)return 2;
        if(!legacy)assert(Controller::receive(sent.data(),sent.size()));
        return 0;
    }
    size_t requestFrom(uint8_t address,uint8_t count){
        assert(address==0x42);
        index=0;
        Wire1.response.clear();
        if(legacy)Wire1.response={1,0,0,0,0};
        else assert(Controller::reply());
        if(corrupt || (count == 16 && hz>maxHz))Wire1.response.back()^=1;
        return Wire1.response.size();
    }
    int read(){return Wire1.response.at(index++);}
};
inline MasterPort Wire;
