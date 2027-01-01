#include <initializer_list>
#include "C3MindMemory.h"
#include <cassert>
#include <cstdio>
using namespace C3Mind;
int main() {
    Model a(31),b(37),c(53);
    Memory m;
    Tokens t;
    for (auto s : {"ajar rina ayah budi","ajar budi ibu ani","ajar ani kota solo"}) {
        assert(t.parse(s) && m.teach(t));
    }
    auto test=[&](const char* s, const char* expected) {
        assert(t.parse(s));
        char out[384]={};
        unsigned x=a.classify(t),y=b.classify(t),z=c.classify(t);
        bool ok=m.answer(t,vote(x,y,z),out,sizeof(out));
        printf("%s => %s [%x %x %x]\n",s,ok?out:"?",x,y,z);
        fflush(stdout);
        assert(expected ? ok && !strcmp(out,expected) : !ok);
    };
    test("Siapa ibu ayah Rina?", "ayah rina = budi. ibu budi = ani.");
    test("kota mama papa rina","ayah rina = budi. ibu budi = ani. kota ani = solo.");
    test("apa warna langit?", "warna langit = biru.");
    test("ibukota jepang","ibukota jepang = tokyo.");
    test("siapa ayah dodi",nullptr);
    test("berapa tinggi langit",nullptr);
    test("apa fungsi rp2040","fungsi rp2040 = klasifikasi.");
    test("siapa papanya rina","ayah rina = budi.");
    assert(t.parse("ibu ayah rina"));
    unsigned local=a.classify(t);
    char out[384]={};
    for (unsigned labels : {vote(local,local,local),vote(local,b.classify(t),local),
                            vote(local,local,c.classify(t))}) {
        assert(m.answer(t,labels,out,sizeof(out)));
        assert(!strcmp(out,"ayah rina = budi. ibu budi = ani."));
    }
    assert(vote(2,3,3)==3 && vote(1,2,3)==1);
    assert(!t.parse("1234567890123456"));
    assert(!t.parse("a b c d e f g h i"));
    assert(t.parse("ajar rina ayah ari") && m.teach(t));
    test("ayah rina","ayah rina = ari.");
    for (unsigned i=0;i<20;++i) {
        char line[64];
        snprintf(line,sizeof(line),"ajar orang%u kota solo",i);
        assert(t.parse(line) && m.teach(t));
    }
    assert(t.parse("ajar baru kota solo") && !m.teach(t));
    assert(t.parse("ajar rina ayah budi") && m.teach(t));
    puts("OK");
}
