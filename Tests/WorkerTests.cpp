#include "../Source/dsp/AnalysisEngine.h"
#include <chrono>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;
int main() {
    try {
        gtm::AnalysisEngine engine;
        engine.prepare(48000);
        const std::set<int> expected{40,47,52};
        std::set<int> active;
        uint64_t epoch=1;
        auto consume=[&] {
            gtm::EventPacket result;
            while(engine.receive(result)) {
                if(result.epoch!=epoch) continue;
                if(result.event.on) active.insert(result.event.note);
                else active.erase(result.event.note);
            }
        };
        auto send=[&](bool tone,int packets) {
            for(int p=0;p<packets;++p) {
                gtm::AudioPacket packet;
                packet.epoch=epoch; packet.count=gtm::AudioPacket::length;
                if(epoch==2) { packet.highPassHz=35.f; packet.adaptiveNoise=true; }
                for(int i=0;i<packet.count;++i) {
                    const int sample=p*packet.count+i;
                    if(tone) for(auto note:expected)
                        packet.samples[i]+=.15f*std::sin(2*gtm::pi*gtm::frequency(note)*sample/48000);
                }
                const auto deadline=std::chrono::steady_clock::now()+2s;
                while(!engine.submit(packet)) {
                    consume();
                    if(std::chrono::steady_clock::now()>deadline) throw std::runtime_error("Worker stalled");
                    std::this_thread::sleep_for(1ms);
                }
                consume();
            }
        };
        auto waitFor=[&](const std::set<int>& desired) {
            const auto deadline=std::chrono::steady_clock::now()+2s;
            do {
                consume();
                if(active==desired) return;
                std::this_thread::sleep_for(2ms);
            } while(std::chrono::steady_clock::now()<deadline);
            throw std::runtime_error("Unexpected polyphonic worker output");
        };
        send(true,180); waitFor(expected);
        send(false,180); waitFor({});
        ++epoch;
        send(true,180); waitFor(expected);
        send(false,180); waitFor({});
        if(engine.overflowEpoch()) throw std::runtime_error("Worker output overflow");
        engine.stop();
        std::cout<<"Audio worker: 48 kHz chord/release and epoch reset passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
}
