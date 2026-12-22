#ifndef SKARAB_BACKEND_STATE_H
#define SKARAB_BACKEND_STATE_H

#include <cstdint>
#include <limits>
#include <cmath>
#include <algorithm>
#include <string>

namespace SkarabControl {

// All access is serialized by the component's command-line secure area.
// The frontend keeps the receiver session open across multiple subscans.
struct BackendState {
    enum class Transfer { Idle, Suspended, Sampling };
    Transfer transfer = Transfer::Idle;
    bool acquiring = false;
    bool enabledSession = false;
    bool selectionUnknown = false;
    bool clockError = false;
    bool commandError = true;
    bool dataError = false;

    bool transferring() const { return transfer != Transfer::Idle; }
    bool busy() const { return transferring() || acquiring; }

    void enabled() {
        acquiring = enabledSession = true;
        selectionUnknown = false;
    }

    void ended() {
        acquiring = enabledSession = selectionUnknown = false;
        transfer = Transfer::Idle;
    }

    // Preserve the bit positions published by the SKARAB BACI status property.
    unsigned long pattern() const {
        return (clockError ? 1u : 0u) | (busy() ? 2u : 0u) |
               (transfer == Transfer::Suspended ? 4u : 0u) |
               (transfer == Transfer::Sampling ? 8u : 0u) |
               (commandError ? 16u : 0u) | (dataError ? 32u : 0u);
    }

    // A remote timestamp anywhere within the request interval is consistent
    // with the local clock. Do not count TCP latency as clock skew.
    void observeClock(std::uint64_t before, std::uint64_t remote,
                      std::uint64_t after, std::uint64_t toleranceUs) {
        const std::uint64_t tolerance = toleranceUs * 10ULL;
        clockError = after < before || (remote < before && before - remote > tolerance) ||
                     (remote > after && remote - after > tolerance);
    }

    bool observeFrontend(const std::string& state, bool active) {
        // Legacy simulator status "ok" toggles per subscan. Production
        // receivers stay up from set-enable through end-schedule.
        if (enabledSession && !active && state != "ok") selectionUnknown = true;
        acquiring = active;
        dataError = state == "error";
        return state != "parked" && state != "configuration-required" &&
               state != "unconfigured" && state != "configuring" && state != "recovering-hmc";
    }
};

// Only the standard named modes already supported by DISCOS are accepted.
// The frontend uses two ADC values per board even for four spectral products.
inline bool standardLayout(const std::string& name, bool& stokes)
{
    for (int id = 1; id <= 34; ++id) {
        if (name == "SKARAB_" + std::to_string(id)) {
            stokes = id == 2 || id == 4 || (id >= 11 && id % 2 == 1);
            return true;
        }
    }
    return false;
}

// The named modes determine firmware and accumulator size on all FPGAs.
inline bool matchesMode(const std::string& name, double bandwidth, long bins)
{
    static const double widths[] = {1400, 1400, 1400, 1400, 750, 640, 512, 375, 320, 256,
        187.5, 160, 128, 93.75, 80, 64, 46.875, 40, 32, 23.4375, 20, 16};
    for (int id = 1; id <= 34; ++id) {
        if (name != "SKARAB_" + std::to_string(id)) continue;
        const int index = id <= 10 ? id - 1 : 10 + (id - 11) / 2;
        const long channels = id <= 2 ? 2048 : (id >= 12 && id % 2 == 0 ? 65536 : 32768);
        return bandwidth == widths[index] && bins == channels;
    }
    return false;
}

// get-integration is in seconds, while the ACS property and NO_DATA header
// are integer milliseconds. Zero is reserved for the pointing transfer.
inline long integrationMs(std::uint32_t count, double seconds, double bandwidth, long bins)
{
    if (!count || !(bandwidth > 0) || bins <= 0 || !std::isfinite(seconds) ||
        seconds <= 0 || seconds > 2147483.647) return 0;
    const double expected = double(count) * bins / (bandwidth * 1e6);
    if (std::abs(seconds - expected) > std::max(1e-12, expected * 1e-9)) return 0;
    return std::max(1L, std::lround(1000 * seconds));
}

// Named modes use real sampling in bypass and complex sampling after decimation.
// IF centers include the station's 0..1400 MHz SKARAB input filter.
inline bool spectralWindow(const std::string& receiver, double bandwidth,
                           double& start, double& sampleRate)
{
    if (bandwidth == 1400.0) {
        start = 0.0;
        sampleRate = 2800.0;
        return true;
    }
    double center;
    if (receiver == "KKG" || receiver == "CCB" || receiver == "CCG" || receiver == "KKC")
        center = 750.0;
    else if (receiver == "CCC" || receiver == "CHC" || receiver == "XXP")
        center = 500.0;
    else if (receiver == "CCCL" || receiver == "CHCL")
        center = 175.0;
    else
        return false;
    // Keep the frontend's centered window even if it exceeds the usable IF.
    start = center - bandwidth / 2.0;
    sampleRate = bandwidth;
    return true;
}

// Logical ADC order is independent of the number of spectral products.
struct FeedSelection {
    long first, second;
    bool all() const { return first == 7 && second == 7; }
    long inputs(long configured) const {
        return all() ? configured : (first == second ? 2 : 4);
    }
    bool valid(long configured, bool multifeed) const {
        if (all()) return multifeed && configured == 14;
        const long maximum = multifeed ? 6 : 0;
        return first >= 0 && first <= maximum && second >= 0 && second <= maximum &&
               first < configured / 2 && second < configured / 2;
    }
    long feed(long i) const { return all() ? i / 2 : (i < 2 ? first : second); }
    long section(long i, bool stokes) const { return stokes ? i / 2 : i; }
};

// TotalPower numbers inputs independently of the current SKARAB selection.
// Never guess a channel when the station mapping is incomplete or ambiguous.
template<class Sequence>
long totalPowerInput(long count, const Sequence& feeds, const Sequence& ifs,
                     long feed, long ifNumber)
{
    if (count <= 0 || feeds.length() != static_cast<unsigned long>(count) ||
        ifs.length() != feeds.length()) return -1;
    long match = -1;
    for (long i = 0; i < count; ++i) {
        if (feeds[i] != feed || ifs[i] != ifNumber) continue;
        if (match >= 0) return -1;
        match = i;
    }
    return match;
}

inline bool validUnixTime(std::uint64_t ticks, std::uint64_t epoch) {
    return ticks && ticks <= std::numeric_limits<std::uint64_t>::max() - epoch;
}

} // namespace SkarabControl
#endif
