#ifndef SKARAB_RECEIVER_WINDOW_H
#define SKARAB_RECEIVER_WINDOW_H

#include <algorithm>
#include <cmath>
#include <string>

namespace SkarabControl {

struct ReceiverBand {
    bool medicina;
    const char* code;
    double low, high, filterLow, filterHigh;

    double lower() const { return std::max(low, filterLow); }
    double upper() const { return std::min(high, filterHigh); }

    // Digital window and useful receiver coverage are different quantities.
    double start(double width) const {
        return width == 1400 ? 0 : (lower() + upper() - width) / 2;
    }
    static double rate(double width) { return width == 1400 ? 2800 : width; }
    double coverage(double first, double width) const {
        return std::max(0.0, std::min(upper(), first + width) - std::max(lower(), first));
    }
    bool usable(double first, double width) const {
        // Negative edges encode lower sidebands in CIRATools::bandLimits.
        return std::isfinite(first) && first >= 0 && first + width <= 1400 &&
               width > 0 && coverage(first, width) > 0;
    }
    bool matches(double first, double width) const {
        // ReceiversBoss can limit the upper edge according to the current LO.
        return std::isfinite(first) && std::isfinite(width) && width > 0 &&
               std::abs(std::max(first, filterLow) - lower()) < 1e-6 &&
               std::abs(std::min(first + width, filterHigh) - upper()) < 1e-6;
    }
};

inline const ReceiverBand* receiverBand(bool medicina, const std::string& code)
{
    static const ReceiverBand bands[] = {
#include "ReceiverBands.inc"
    };
    for (const auto& band : bands)
        if (medicina == band.medicina && code == band.code) return &band;
    return nullptr;
}

inline std::string frontendCode(bool medicina, const std::string& code, const std::string& mode)
{
    if (medicina && (code == "CCC" || code == "CHC")) {
        if (mode == "NARROWBANDWIDTH") return code + "L";
        if (mode != "NORMAL") return "";
    }
    return code;
}

} // namespace SkarabControl
#endif
