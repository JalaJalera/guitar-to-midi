// Adapted from gdi2m_core.h: platform-independent decoder with logit-array input.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace gdi2m {
struct DecoderConfig {
    // threshold/rearmFrac/susOff used to be literals here AND separate
    // defaults in metrics.decode_events - two copies, two languages, no tie
    // between them (the threshold copy alone cost ~0.2 F1 of measurement
    // error when logged curves used 0.5 against a 0.85 decode). Now ride the
    // sidecar; the values below are config.py's, kept as fallback only.
    float threshold = 0.85f;
    float rearmFrac = 0.5f;
    float susOff = 0.35f;
    // PRECISE MODE, 0 = off. See config.onset_confirm: the fire needs a
    // second frame above this level as well as the crossing.
    float confirm = 0.0f;
    // Which of the two frames the note is emitted on. false (default) waits
    // for the second and emits there, so a refused spike never reaches the
    // wire (costs one frame per note). true emits at the crossing and
    // RETRACTS on the second frame if the head fell below `confirm` - no
    // latency, but a refused spike is already sent and gets a note-off a
    // frame later.
    bool confirmCancel = false;
    int minGap = 2;
    int offHold = 8;
    int minPitch = 36;
};

class Decoder {
public:
    Decoder(int pitches, DecoderConfig cfg)
        : cfg_(cfg), st_(static_cast<size_t>(pitches)) {}

    // `cancelled` marks a release RETRACTING a note-on emitted one frame
    // earlier (confirmCancel mode). Caller must still send it - the note-on
    // is already on the wire - but must not record it as an event.
    struct Note { int pitch; bool on; int frame; bool cancelled = false; };

    void reset() { for (Row& s : st_) s = Row{}; }

    // The four HOST_FIELDS, tunable live (config.py calls these safe to
    // change by ear). Touches no row state, so a sounding note keeps its
    // history; only the lines it's judged against move.
    void setLevels(float threshold, float confirm, float susOff, int offHold,
                   bool confirmCancel) {
        cfg_.threshold = threshold;
        cfg_.confirm = confirm;
        cfg_.susOff = susOff;
        cfg_.offHold = offHold;
        cfg_.confirmCancel = confirmCancel;
    }
    const DecoderConfig& config() const { return cfg_; }

    // Appends whatever the frame produced. note.on == false is a release.
    void step(int t, const float* onset, const float* sustain, std::vector<Note>& emitted) {
        for (size_t row = 0; row < st_.size(); ++row) {
            Row& s = st_[row];
            const int pitch = cfg_.minPitch + static_cast<int>(row);
            const float p = sigmoid(onset[row]);
            const bool over = p > cfg_.threshold;
            const bool precise = cfg_.confirm > 0.0f && !cfg_.confirmCancel;
            // Standard: first frame above threshold. Precise: the frame
            // after one, still hot - reads only prevOver, so no lookahead,
            // and the note is stamped one frame later than the crossing.
            // Written as a two-frame TEST rather than a confirmed crossing:
            // a refused candidate must stay free to retry next frame, or a
            // confirm level above threshold would dead-lock the row.
            const bool crossing = precise ? (s.prevOver && p > cfg_.confirm)
                                          : (over && !s.prevOver);

            // (0) RETRACTION, before anything else touches the row this
            // frame. A note fired last frame in cancel mode is provisional:
            // if the head fell below `confirm`, it was a spike, withdraw it.
            // The refractory is deliberately NOT rewound - letting an
            // unstable row fire again immediately is the machine-gunning
            // the Schmitt trigger exists to stop.
            if (s.pending) {
                s.pending = false;
                if (s.active && p <= cfg_.confirm) {
                    emitted.push_back({pitch, false, t, true});
                    s.active = false;
                }
            }

            // (1) EXPIRY FIRST, before this frame's sustain value is looked
            // at: the frame that trips the debounce must never renew it, or
            // any frame above sus_off extends the note forever (the
            // per-string port once measured offsets drifting 34 frames).
            if (s.active && t - s.lastGood > cfg_.offHold) {
                emitted.push_back({pitch, false, s.lastGood + 1});
                s.active = false;
            }

            bool fired = false;
            if (crossing && (s.lastFire < 0 ||
                             (t - s.lastFire > cfg_.minGap && s.armed))) {
                // A new fire on a sounding row ends the old note at
                // min(lastGood + 1, t), not t: bounded by the next fire AND
                // the debounce, whichever came first.
                if (s.active)
                    emitted.push_back({pitch, false,
                                       std::min(s.lastGood + 1, t)});
                // the new note is emitted at the crossing itself
                s.active = true;
                s.lastGood = t;
                s.lastFire = t;
                s.armed = false;
                fired = true;
                s.pending = cfg_.confirm > 0.0f && cfg_.confirmCancel;
                emitted.push_back({pitch, true, t});
            }

            // (2) only now may this frame renew the sustaining note (the
            // fire frame itself already set lastGood above)
            if (s.active && !fired && sigmoid(sustain[row]) > cfg_.susOff)
                s.lastGood = t;

            if (p <= cfg_.threshold * cfg_.rearmFrac) s.armed = true;
            s.prevOver = over;
        }
    }

    // Anything still ringing when the audio ends.
    void flush(int t, std::vector<Note>& emitted) {
        for (size_t row = 0; row < st_.size(); ++row) {
            Row& s = st_[row];
            if (s.active) {
                emitted.push_back({cfg_.minPitch + static_cast<int>(row),
                                   false, std::min(s.lastGood + 1, t)});
                s.active = false;
            }
        }
    }

private:
    struct Row {
        bool prevOver = false, armed = true, active = false;
        bool pending = false;      // fired last frame, awaiting confirmation
        int lastFire = -1, lastGood = -1;
    };

    static float sigmoid(float x) { return 1.0f / (1.0f + std::exp(-x)); }

    DecoderConfig cfg_;
    std::vector<Row> st_;
};


}

