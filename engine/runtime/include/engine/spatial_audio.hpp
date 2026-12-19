#pragma once
#include "engine/voice_mixer.hpp"
#include <cmath>

namespace engine::audio {

// The adapter chooses world units and orientation. Two-channel panning only
// needs the listener's right axis. Apply updates on the mixer owner between
// batches. Keep the mixer alive longer than its spatial scene.
struct AudioPoint { float x{}, y{}, z{}; };
struct Listener { AudioPoint position{}, right{1,0,0}; };
struct Emitter {
    AudioPoint position{};
    float nearDistance{}, farDistance{};
    float gain=1, environmentSend=0;
    bool direct=true;
};

template<std::size_t Capacity>
class SpatialScene {
    using Mixer=VoiceMixer<Capacity>;
    using Id=typename Mixer::Id;
    using Route=typename Mixer::Route;
    struct Binding {
        Id id{};
        Route authored{};
        Emitter emitter{};
    };
    Mixer& mixer;
    std::array<Binding,Capacity> bindings{};
    Listener listener{};
    std::uint64_t epoch{};
    bool enabled{};

    Route resolve(const Binding& b) const {
        const auto& e=b.emitter;
        if (!enabled || !std::isfinite(e.nearDistance) || !std::isfinite(e.farDistance) ||
            e.nearDistance<0 || e.farDistance<=e.nearDistance ||
            !std::isfinite(e.gain) || !std::isfinite(e.environmentSend)) return b.authored;
        const auto p=listener.position, r=listener.right;
        const double x=double(e.position.x)-p.x, y=double(e.position.y)-p.y, z=double(e.position.z)-p.z;
        const double distance=std::hypot(x,y,z);
        const double axis=std::hypot(double(r.x),double(r.y),double(r.z));
        if (!std::isfinite(distance) || !std::isfinite(axis) || axis<1e-8) return b.authored;
        const double balance=distance>0 ? (x*r.x+y*r.y+z*r.z)/(axis*distance) : 0;
        const double attenuation=std::clamp((double(e.farDistance)-distance)/
                                           (double(e.farDistance)-e.nearDistance),0.,1.);
        auto q15=[](double v){ return int(std::round(std::clamp(v,-1.,1.)*32768)); };
        auto route=Route::pan(q15(attenuation*std::clamp(e.gain,0.f,1.f)),q15(balance));
        route.directLeft=route.directRight=e.direct;
        route.sendGain=q15(std::max(0.f,e.environmentSend));
        route.sendLeft=route.sendRight=route.sendGain>0;
        return route;
    }
    void refresh() {
        for (auto& b:bindings)
            if (b.id && !mixer.route(b.id,resolve(b))) b={};
    }
    void release() {
        for (auto& b:bindings) {
            if (b.id) mixer.stop(b.id);
            b={};
        }
    }
public:
    explicit SpatialScene(Mixer& owner):mixer(owner) {}
    SpatialScene(const SpatialScene&)=delete;
    SpatialScene& operator=(const SpatialScene&)=delete;
    ~SpatialScene() { release(); }

    // Only explicitly bound voices belong to this scene. Music and UI can
    // share the pool without being stopped when an area changes.
    std::uint64_t begin(Listener view, bool spatial) {
        release();
        listener=view;
        enabled=spatial;
        return ++epoch;
    }
    bool listen(std::uint64_t scene, Listener view, bool spatial) {
        if (!epoch || scene!=epoch) return false;
        listener=view;
        enabled=spatial;
        refresh();
        return true;
    }
    // Bind or move one existing voice. The caller supplies its unmodified
    // route for bypass. Unsupported cues need no binding at all.
    bool place(std::uint64_t scene, Id id, Emitter emitter, Route authored) {
        if (!epoch || scene!=epoch || !id) return false;
        Binding b{id,authored,emitter};
        if (!mixer.route(id,resolve(b))) return false;
        bindings[id.slot]=b;
        return true;
    }
};
} // namespace engine::audio
