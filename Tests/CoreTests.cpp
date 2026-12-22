#include "../Source/dsp/SpectralDetector.h"
#include "../ThirdParty/gdi2m/Resampler.h"
#include "../ThirdParty/gdi2m/Decoder.h"
#include <iostream>
#include <set>
#include "../Source/dsp/SpscQueue.h"
#include <stdexcept>

void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void chord(const std::initializer_list<int> notes, bool harmonics) {
    gtm::SpectralDetector d;
    std::set<int> active, heard;
    for (int i = 0; i < gtm::modelRate; ++i) {
        float x = 0;
        if (i < gtm::modelRate/2)
            for (int n : notes) {
                const float f = gtm::frequency(n);
                const float phase = 2*gtm::pi*f*i/gtm::modelRate;
                x += .12f * std::sin(phase);
                if (harmonics) x += .04f*std::sin(2*phase) + .018f*std::sin(3*phase);
            }
        auto e = d.push(x,-48,.5f);
        for (int j=0;j<e.size;++j) {
            const auto v=e.data[j];
            if (v.on) { active.insert(v.note); heard.insert(v.note); }
            else active.erase(v.note);
        }
        if (i == gtm::modelRate/2-1) {
            std::cerr<<"active:";
            for(int n:active) std::cerr<<" "<<n;
            std::cerr<<" expected:";
            for(int n:notes) std::cerr<<" "<<n;
            std::cerr<<"\n";
            for(int n:notes) require(active.count(n), "missing note");
            require(active.size()==notes.size(), "false note in steady state");
        }
    }
    require(active.empty(),"stuck note");
    require(heard==std::set<int>(notes),"transient false note");
}
// Feed silence before each pick so the attack crosses partial FFT windows.
void brightString(int root, float second, float third, float fourth = 0.f, float fifth = 0.f) {
    gtm::SpectralDetector detector;
    std::vector<int> attacks;
    for (int i = -3000; i < 15000; ++i) {
        const float p = 2 * gtm::pi * gtm::frequency(root) * i / gtm::modelRate;
        const float x = i < 0 || i >= 12000 ? 0.f : .12f * (std::sin(p)
            + second * std::sin(2*p) + third * std::sin(3*p)
            + fourth * std::sin(4*p) + fifth * std::sin(5*p));
        const auto events = detector.push(x, -48, .5f);
        for (int j = 0; j < events.size; ++j)
            if (events.data[j].on) attacks.push_back(events.data[j].note);
    }
    require(attacks == std::vector<int>{root}, "bright single string misdetected");
}

void delayedPick(int interval) {
    gtm::SpectralDetector detector;
    constexpr int root = 45;
    std::set<int> active;
    for (int i = 0; i < gtm::modelRate; ++i) {
        const float p = 2 * gtm::pi * i / gtm::modelRate;
        float x = .12f * std::sin(p * gtm::frequency(root));
        if (i >= gtm::modelRate / 2)
            x += .075f * std::sin(p * gtm::frequency(root + interval));
        const auto events = detector.push(x, -48, .5f);
        for (int j = 0; j < events.size; ++j) {
            const auto& event = events.data[j];
            if (event.on) active.insert(event.note);
            else active.erase(event.note);
        }
        if (i < gtm::modelRate / 2)
            require(!active.count(root + interval), "upper note triggered before pick");
        if (i > 3 * gtm::modelRate / 4)
            require(active.size() == 2 && active.count(root) && active.count(root + interval),
                    "independently picked upper note lost");
    }
}

int main() {
    try {
        chord({40},false); chord({40,47,52},false); chord({48,52,55},true);
        chord({40,47,52,56,59,64},true);
        for (int root : {40, 45, 50, 55, 59, 64}) {
            brightString(root, .80f, .65f);
            brightString(root, .85f, .10f);
            brightString(root, .10f, .80f);
            brightString(root, .70f, .50f, .25f, .14f);
        }
        chord({45, 57}, false);
        chord({45, 64}, false);
        delayedPick(12);
        delayedPick(19);
        gtm::SpectralDetector silent;
        for(int i=0;i<gtm::modelRate/4;++i)
            require(silent.push(0.f,-48,.5f).size==0,"silence emitted a note");
        gtm::SpscQueue<int,4> queue; int v=0;
        require(queue.push(1)&&queue.push(2)&&queue.push(3)&&!queue.push(4),"queue overflow");
        require(queue.pop(v)&&v==1&&queue.push(4),"queue wrap");
        require(queue.pop(v)&&v==2&&queue.pop(v)&&v==3&&queue.pop(v)&&v==4&&!queue.pop(v),"queue order");
        gdi2m::Resampler r; std::string err;
        require(r.init(48000, 24000, 256, err),"resampler init");
        std::vector<float> a(48000, .2f), b(r.maxOutputFor(a.size()));
        auto n=r.process(a.data(),a.size(),b.data(),b.size());
        require(n>=23980 && n<=24000,"resampled count");
        require(std::abs(b[n-1]-.2f)<.002f,"resampler DC");
        require(r.init(44100,24000,128,err),"44.1 kHz resampler init");
        a.assign(44100,.2f); b.resize(r.maxOutputFor(a.size()));
        n=r.process(a.data(),a.size(),b.data(),b.size());
        require(n>=23980&&n<=24000&&std::abs(b[n-1]-.2f)<.002f,"44.1 kHz resampling");
        gdi2m::DecoderConfig dc; gdi2m::Decoder decoder(3,dc);
        float on[]{9,-9,9}, sus[]{9,-9,9}; std::vector<gdi2m::Decoder::Note> ev;
        decoder.step(0,on,sus,ev);
        require(ev.size()==2 && ev[0].on && ev[1].on,"gdi2m decoder chord");
        ev.clear(); decoder.flush(1,ev);
        require(ev.size()==2 && !ev[0].on && !ev[1].on,"gdi2m decoder flush");
        std::cout<<"All core tests passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
}
