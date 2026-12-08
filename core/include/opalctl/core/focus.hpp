#pragma once
// Autofocus run by the host.
//
// Why it exists (measured 2026-11-18 on a static scene, firmware 4.10 booted
// into RAM): a lens position set by hand holds exactly, but neither of the
// firmware's own focus loops is usable from a host graph. Opal's PDAF node
// never settles (the lens kept searching between positions 136 and 205), and
// the built-in continuous autofocus wanders off the peak (it came to rest at
// 139, then 106, where the picture was half as sharp as at 133).
//
// So the host does it: sweep the lens once and hold the sharpest position.
// A held lens cannot hunt. To notice a subject that has moved, it probes:
// every few seconds, and sooner if sharpness changed and stayed changed, it
// tries one small step either side (too small to see) and follows whichever
// is clearly sharper. "Clearly" is measured against how much the picture
// itself is changing, so a moving subject does not push the lens around.
//
// This file is the search itself: pure, fed one measurement per frame, and
// answering with the lens position to command, if any.

#include <optional>
#include <utility>
#include <vector>

namespace opalctl::core {

struct FocusConfig {
    int lo = 100, hi = 200;        // lens range the sweep covers
    int coarseStep = 14;
    int fineStep = 3, fineSpan = 9;
    int climbStep = 3;
    int minLens = 60, maxLens = 240;  // a climb never leaves this range
    int skipFrames = 4;            // frames ignored after a lens move
    int sampleFrames = 3;          // frames averaged per position
    double gain = 1.015;           // a step must be this much sharper to count,
    double unrestFactor = 2.0;     // ...and beat the picture's own change by this factor
    double probeSeconds = 15.0;    // probe this often while held
    double changeRatio = 0.35;     // sharpness change that asks for a probe sooner
    double changeSeconds = 3.0;    // ...if it lasts this long
    double cooldownSeconds = 6.0;  // least time between two probes
    double minLuma = 12;           // darker than this, sharpness is only noise
    double lostRatio = 0.5;        // a drop this deep that a climb cannot repair calls for a sweep
};

struct FocusSample {
    double t = 0;        // seconds, monotonic
    long frame = 0;      // frame counter; a repeated value is ignored
    double sharpness = 0;
    double luma = 0;
};

struct FocusResult {
    const char* kind = "";  // "sweep" | "climb"
    int position = -1;
    double sharpness = 0;
    int positionsTried = 0;
    bool moved = false;     // the held position changed
};

class FocusSearch {
   public:
    enum class Phase { Off, Sweep, Refine, Climb, Settle, Locked };

    explicit FocusSearch(FocusConfig cfg = {}) : cfg_(cfg) {}

    void sweep();   // search the whole range
    void resume();  // the stream restarted: return to the held position and re-check around it
    void off();     // stop; the held position is remembered

    // One measurement in, at most one lens command out.
    std::optional<int> feed(const FocusSample& s);

    Phase phase() const { return phase_; }
    bool searching() const { return phase_ != Phase::Off && phase_ != Phase::Locked; }
    int held() const { return held_; }
    double reference() const { return reference_; }
    // The outcome of a search that just finished; empty otherwise.
    std::optional<FocusResult> takeResult();

   private:
    void beginClimb();
    void measured(int position, double sharpness, double t);
    void settleAt(int position, const char* kind);
    void watch(const FocusSample& s);

    FocusConfig cfg_;
    Phase phase_ = Phase::Off;
    int held_ = -1;
    double reference_ = -1;
    long lastFrame_ = -1;

    int pending_ = -1;   // position to command on the next feed
    int current_ = -1;   // position being measured
    long commandedAt_ = 0;
    std::vector<double> samples_;

    std::vector<int> plan_;
    std::size_t planIndex_ = 0;
    std::vector<std::pair<int, double>> results_;

    // A probe: the held position, one step up, the held position again (how
    // much did the picture change by itself meanwhile?), one step down; then
    // onward in the better direction for as long as it keeps improving.
    enum class Probe { Start, Up, Recheck, Down, Follow };
    Probe probe_ = Probe::Start;
    int climbStart_ = -1, climbDirection_ = 0;
    bool climbMoved_ = false;
    double startSharpness_ = -1, upSharpness_ = -1, needed_ = 1.0;
    int bestPosition_ = -1;
    double bestSharpness_ = -1;
    double referenceBefore_ = -1;

    const char* kind_ = "";
    int tried_ = 0;
    double lockedAt_ = 0, changeSince_ = -1, lightSince_ = -1;
    bool sweepAfterDark_ = false;
    std::optional<FocusResult> result_;
};

const char* name(FocusSearch::Phase p);

}  // namespace opalctl::core
