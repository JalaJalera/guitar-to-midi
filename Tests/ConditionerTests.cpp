#include "InputConditioner.h"
#include <iostream>
#include <random>
#include <stdexcept>

using namespace gtm;
static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
static double attenuation(float hz, bool adaptive) {
    InputConditioner pre;
    pre.configure(35,adaptive,-48);
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> noise(-.005f,.005f);
    double in=0,out=0;
    for (int i=0;i<modelRate*3;++i) {
        float x=hz==0 ? noise(rng) : .15f*std::sin(2*pi*hz*i/modelRate);
        float y=pre.process(x);
        if(i>=2*modelRate) { in+=x*x; out+=y*y; }
    }
    const auto db=10*std::log10(out/in);
    std::cout<<hz<<" Hz (0 = noise), adaptive "<<adaptive<<": "<<db<<" dB\n";
    return db;
}
int main() {
    InputConditioner pre;
    pre.configure(0,false,-48);
    for(int i=0;i<modelRate;++i) {
        const float x=.1f*std::sin(i*.1f);
        check(pre.process(x)==x,"Bypass is not transparent");
    }
    pre.reset();
    pre.configure(35,true,-48);
    check(pre.process(0)==0,"Stale state after reset");
    for(int i=0;i<modelRate;++i) pre.process(.1f);
    check(std::abs(pre.process(.1f))<.00001f,"DC rejection");
    check(attenuation(12,false)<-18,"Rumble rejection");
    check(attenuation(82.41f,true)>-.2,"Low E attenuation");
    check(attenuation(0,true)<-5,"Adaptive attenuation");
    check(attenuation(440,true)>-.05,"Sustain attenuation");
    pre.configure(0,false,-48);
    for(int i=0;i<2400;++i) pre.process(.1f);
    check(pre.process(.1f)==.1f,"Bypass transition");
}
