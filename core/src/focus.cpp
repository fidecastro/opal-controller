#include "opalctl/core/focus.hpp"

#include <algorithm>
#include <cmath>

namespace opalctl::core {

const char* name(FocusSearch::Phase p) {
    switch(p) {
        case FocusSearch::Phase::Off: return "off";
        case FocusSearch::Phase::Sweep: return "sweep";
        case FocusSearch::Phase::Refine: return "refine";
        case FocusSearch::Phase::Climb: return "climb";
        case FocusSearch::Phase::Settle: return "settle";
        case FocusSearch::Phase::Locked: return "locked";
    }
    return "?";
}

void FocusSearch::sweep() {
    phase_ = Phase::Sweep;
    kind_ = "sweep";
    tried_ = 0;
    plan_.clear();
    for(int p = cfg_.lo; p <= cfg_.hi; p += cfg_.coarseStep) plan_.push_back(p);
    planIndex_ = 0;
    results_.clear();
    pending_ = plan_.front();
    changeSince_ = -1;
    sweepAfterDark_ = false;
}

void FocusSearch::beginClimb() {
    phase_ = Phase::Climb;
    kind_ = "climb";
    tried_ = 0;
    probe_ = Probe::Start;
    climbStart_ = held_;
    climbDirection_ = 0;
    climbMoved_ = false;
    needed_ = cfg_.gain;
    bestPosition_ = -1;
    bestSharpness_ = -1;
    referenceBefore_ = reference_;
    pending_ = held_;
    changeSince_ = -1;
}

void FocusSearch::resume() {
    if(held_ < 0) {
        sweep();
    } else {
        beginClimb();
    }
}

void FocusSearch::off() {
    phase_ = Phase::Off;
    pending_ = -1;
}

std::optional<FocusResult> FocusSearch::takeResult() {
    auto r = result_;
    result_.reset();
    return r;
}

void FocusSearch::settleAt(int position, const char* kind) {
    phase_ = Phase::Settle;
    kind_ = kind;
    pending_ = position;
}

std::optional<int> FocusSearch::feed(const FocusSample& s) {
    if(phase_ == Phase::Off) return std::nullopt;
    if(s.frame == lastFrame_) return std::nullopt;
    lastFrame_ = s.frame;

    if(phase_ == Phase::Locked) {
        watch(s);
        if(pending_ < 0) return std::nullopt;
    } else if(pending_ < 0) {
        // Measuring the position commanded earlier.
        if(s.luma < cfg_.minLuma) {
            // Too dark to tell sharp from blurred: stop where focus was last
            // known good and search again when the light returns.
            const int back = held_ >= 0 ? held_ : (cfg_.lo + cfg_.hi) / 2;
            held_ = back;
            reference_ = -1;
            sweepAfterDark_ = true;
            phase_ = Phase::Locked;
            lockedAt_ = s.t;
            lightSince_ = -1;
            current_ = back;
            return back;
        }
        if(s.frame < commandedAt_ + cfg_.skipFrames) return std::nullopt;
        samples_.push_back(s.sharpness);
        if(static_cast<int>(samples_.size()) < cfg_.sampleFrames) return std::nullopt;
        double sum = 0;
        for(double v : samples_) sum += v;
        measured(current_, sum / samples_.size(), s.t);
        if(pending_ < 0) return std::nullopt;
    }

    current_ = pending_;
    pending_ = -1;
    commandedAt_ = s.frame;
    samples_.clear();
    return current_;
}

void FocusSearch::measured(int position, double sharpness, double t) {
    tried_++;
    const auto best = [this]() {
        return *std::max_element(results_.begin(), results_.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    };

    switch(phase_) {
        case Phase::Sweep: {
            results_.emplace_back(position, sharpness);
            if(++planIndex_ < plan_.size()) {
                pending_ = plan_[planIndex_];
                return;
            }
            // Look closer around the best coarse position.
            const int centre = best().first;
            plan_.clear();
            for(int p = centre - cfg_.fineSpan; p <= centre + cfg_.fineSpan; p += cfg_.fineStep) {
                if(p != centre && p >= cfg_.minLens && p <= cfg_.maxLens) plan_.push_back(p);
            }
            planIndex_ = 0;
            phase_ = Phase::Refine;
            pending_ = plan_.front();
            return;
        }
        case Phase::Refine: {
            results_.emplace_back(position, sharpness);
            if(++planIndex_ < plan_.size()) {
                pending_ = plan_[planIndex_];
                return;
            }
            settleAt(best().first, "sweep");
            return;
        }
        case Phase::Climb: {
            const auto inRange = [this](int p) { return p >= cfg_.minLens && p <= cfg_.maxLens; };
            const auto finish = [this]() {
                // Nothing nearby is sharper. If the picture is far softer
                // than it was, the lens may be too far out for small steps
                // to find the way back: look everywhere.
                if(!climbMoved_ && referenceBefore_ > 0 && bestSharpness_ < referenceBefore_ * cfg_.lostRatio) {
                    sweep();
                } else {
                    settleAt(bestPosition_, "climb");
                }
            };
            const int up = climbStart_ + cfg_.climbStep, down = climbStart_ - cfg_.climbStep;
            switch(probe_) {
                case Probe::Start:
                    startSharpness_ = sharpness;
                    bestPosition_ = position;
                    bestSharpness_ = sharpness;
                    if(inRange(up)) {
                        probe_ = Probe::Up;
                        pending_ = up;
                    } else {
                        needed_ = cfg_.gain;
                        probe_ = Probe::Down;
                        pending_ = down;
                    }
                    return;
                case Probe::Up:
                    upSharpness_ = sharpness;
                    probe_ = Probe::Recheck;
                    pending_ = climbStart_;
                    return;
                case Probe::Recheck: {
                    // The same position measured twice, a moment apart: the
                    // difference is the picture moving, not the lens.
                    const double unrest = std::fabs(sharpness - startSharpness_) / std::max(startSharpness_, 1e-9);
                    needed_ = 1.0 + std::max(cfg_.gain - 1.0, cfg_.unrestFactor * unrest);
                    const double base = std::max(startSharpness_, sharpness);
                    bestSharpness_ = base;
                    if(upSharpness_ > base * needed_) {
                        bestPosition_ = up;
                        bestSharpness_ = upSharpness_;
                        climbMoved_ = true;
                        climbDirection_ = +1;
                        probe_ = Probe::Follow;
                        if(inRange(up + cfg_.climbStep)) {
                            pending_ = up + cfg_.climbStep;
                        } else {
                            finish();
                        }
                    } else if(inRange(down)) {
                        probe_ = Probe::Down;
                        pending_ = down;
                    } else {
                        finish();
                    }
                    return;
                }
                case Probe::Down:
                    if(sharpness > bestSharpness_ * needed_) {
                        bestPosition_ = position;
                        bestSharpness_ = sharpness;
                        climbMoved_ = true;
                        climbDirection_ = -1;
                        probe_ = Probe::Follow;
                        if(inRange(position - cfg_.climbStep)) {
                            pending_ = position - cfg_.climbStep;
                            return;
                        }
                    }
                    finish();
                    return;
                case Probe::Follow:
                    if(sharpness > bestSharpness_ * needed_) {
                        bestPosition_ = position;
                        bestSharpness_ = sharpness;
                        const int next = position + climbDirection_ * cfg_.climbStep;
                        if(inRange(next)) {
                            pending_ = next;
                            return;
                        }
                    }
                    finish();
                    return;
            }
            return;
        }
        case Phase::Settle: {
            const bool moved = position != held_;
            held_ = position;
            reference_ = sharpness;
            phase_ = Phase::Locked;
            lockedAt_ = t;
            changeSince_ = -1;
            result_ = FocusResult{kind_, position, sharpness, tried_, moved};
            return;
        }
        default:
            return;
    }
}

// Locked: the lens stays put between probes. A probe is due every
// probeSeconds, and sooner when sharpness has changed and stayed changed, in
// either direction - a subject arriving makes the picture sharper just as
// readily as losing focus makes it softer.
void FocusSearch::watch(const FocusSample& s) {
    if(s.luma < cfg_.minLuma) {
        changeSince_ = -1;
        lightSince_ = -1;
        return;
    }
    if(reference_ <= 0) {
        // Locked blind (it was dark). With light back for a moment, search.
        if(lightSince_ < 0) lightSince_ = s.t;
        if(s.t - lightSince_ >= 1.0) {
            if(sweepAfterDark_) {
                sweep();
            } else {
                beginClimb();
            }
        }
        return;
    }
    if(s.t - lockedAt_ >= cfg_.probeSeconds) {
        beginClimb();
        return;
    }
    if(std::fabs(s.sharpness / reference_ - 1.0) <= cfg_.changeRatio) {
        changeSince_ = -1;
        return;
    }
    if(changeSince_ < 0) changeSince_ = s.t;
    if(s.t - changeSince_ >= cfg_.changeSeconds && s.t - lockedAt_ >= cfg_.cooldownSeconds) beginClimb();
}

}  // namespace opalctl::core
