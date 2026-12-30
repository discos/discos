#ifndef SKARAB_CALIBRATION_H
#define SKARAB_CALIBRATION_H

#include "BackendState.h"
#include "Common.h"
#include <array>
#include <atomic>
#include <memory>
#include <stdexcept>

namespace SkarabControl {

// A prepared stream may outlive its calibration. Only the validity flag is
// shared with the sender. The command-line secure area owns all other state.
struct PointingScale {
    long feed = -1;
    std::array<double, 2> ratio{};
    std::shared_ptr<const std::atomic<bool>> current;

    bool valid() const { return current && current->load(); }
    bool has(long chain) const {
        return valid() && chain >= 0 && chain < 2 && ratio[chain] > 0;
    }
    double kelvin(long chain, double power) const {
        if (!has(chain))
            throw std::runtime_error("Missing or expired SKARAB pointing calibration");
        const double value = power * ratio[chain]; // getZero() returns zero counts.
        if (!std::isfinite(value) || value < 0)
            throw std::runtime_error("Invalid SKARAB pointing temperature");
        return value;
    }
};

class Calibration {
    struct Entry {
        double tsys = 0;
        double ratio = 0;
        bool valid = false;
    };
    std::array<Entry, MAX_SECTION_NUMBER> entries{};
    std::shared_ptr<std::atomic<bool>> stream;
    long streamFeed = -1;

public:
    void revoke() {
        if (stream) stream->store(false);
        stream.reset();
        streamFeed = -1;
    }
    void reset() {
        revoke();
        entries.fill(Entry{});
    }
    void invalidate(long physical) {
        entries[physical] = Entry{};
        if (physical / 2 == streamFeed) revoke();
    }
    double temperature(long physical) const { return entries[physical].tsys; }
    bool valid(long physical) const { return entries[physical].valid; }

    // One publication for the entire logical vector. A failed measurement
    // must not leave the previous factors available for a later pointing.
    template<class Sequence>
    bool save(FeedSelection selected, long inputs, const Sequence& tsys, const Sequence& ratio) {
        reset();
        if (!selected.valid(MAX_SECTION_NUMBER, true) ||
            inputs != selected.inputs(inputs) || inputs <= 0 || inputs > MAX_SECTION_NUMBER || inputs % 2 ||
            tsys.length() != static_cast<unsigned long>(inputs) || ratio.length() != tsys.length())
            return false;
        auto next = entries;
        for (long i = 0; i < inputs; ++i) {
            const long physical = selected.physical(i);
            if (physical < 0 || physical >= MAX_SECTION_NUMBER) return false;
            const double t = tsys[i], k = ratio[i];
            const bool missing = (t == -1 && k == 1);
            if (!std::isfinite(t) || !std::isfinite(k) || k <= 0 || (t < 0 && !missing))
                return false;
            next[physical].tsys = t;
            next[physical].ratio = k;
            next[physical].valid = !missing;
        }
        entries = next;
        return true;
    }

    PointingScale prepare(FeedSelection selected, bool stokes) {
        revoke();
        PointingScale scale;
        if (!selected.valid(MAX_SECTION_NUMBER, true))
            throw std::runtime_error("Invalid SKARAB pointing feed");
        scale.feed = selected.pointingFeed();
        for (long chain = 0; chain < (stokes ? 1 : 2); ++chain) {
            const auto& entry = entries[2 * scale.feed + chain];
            if (!entry.valid)
                throw std::runtime_error("Measure Tsys before pointing: missing feed " +
                                         std::to_string(scale.feed) + " IF" + std::to_string(chain));
            scale.ratio[chain] = entry.ratio;
        }
        streamFeed = scale.feed;
        stream = std::make_shared<std::atomic<bool>>(true);
        scale.current = stream;
        return scale;
    }
};

} // namespace SkarabControl
#endif
