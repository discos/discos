#include "BackendState.h"
#include "ReceiverWindow.h"
#include "Calibration.h"
#include <cassert>
#include <iostream>
#include <vector>

using SkarabControl::BackendState;
using SkarabControl::FeedSelection;

struct Channels : std::vector<long> {
    using std::vector<long>::vector;
    size_t length() const { return size(); }
};

int main()
{
    using Transfer = BackendState::Transfer;
    BackendState state;
    assert(state.pattern() == 16 && !state.busy());
    state.commandError = false;
    assert(state.observeFrontend("calibration-required", false));
    assert(state.pattern() == 0);

    state.enabled();
    assert(state.pattern() == 2);
    state.transfer = Transfer::Suspended;
    assert(state.observeFrontend("ready", true) && state.pattern() == 6);
    state.transfer = Transfer::Sampling;
    assert(state.observeFrontend("ok", false) && state.pattern() == 10);
    assert(!state.selectionUnknown);
    assert(state.observeFrontend("error", false) && state.pattern() == 42);
    assert(state.selectionUnknown);
    state.commandError = true;
    assert(state.pattern() == 58);
    state.commandError = false;
    state.observeFrontend("ready", true);
    assert(state.selectionUnknown && state.pattern() == 10);
    state.ended();
    assert(!state.selectionUnknown && !state.busy() && state.pattern() == 0);

    state.enabled();
    state.observeFrontend("ready", false);
    assert(state.selectionUnknown);
    state.enabled();
    assert(!state.selectionUnknown);
    state.connectionLost();
    assert(state.commandError && state.selectionUnknown);
    assert(state.observeFrontend("ready", true) && state.selectionUnknown);
    state.enabled();
    assert(!state.selectionUnknown);
    state.ended();
    state.connectionLost();
    assert(!state.selectionUnknown);
    state.commandError = false;
    for (auto name : {"configuration-required", "unconfigured", "parked", "configuring", "recovering-hmc"})
        assert(!state.observeFrontend(name, false));

    // Tolerance is configured in microseconds, timestamps use 100 ns.
    state.observeClock(1000, 900, 1100, 10);
    assert(!state.clockError);
    state.observeClock(1000, 899, 1100, 10);
    assert(state.pattern() == 1);
    state.observeClock(1000, 1201, 1100, 10);
    assert(state.clockError);
    state.observeClock(1000, 1200, 1100, 10);
    assert(!state.clockError);
    state.observeClock(1100, 1050, 1000, 10);
    assert(state.clockError);
    state.observeClock(1000, 1050, 1100, 0);
    assert(!state.clockError);
    assert(!SkarabControl::validUnixTime(0, 1));
    assert(!SkarabControl::validUnixTime(UINT64_MAX, 1));
    assert(SkarabControl::validUnixTime(UINT64_MAX - 1, 1));

    bool stokes;
    for (int i = 1; i <= 34; ++i) {
        assert(SkarabControl::standardLayout("SKARAB_" + std::to_string(i), stokes));
        const int full[] = {2,4,11,13,15,17,19,21,23,25,27,29,31,33};
        bool expected = false;
        for (int id : full) if (i == id) expected = true;
        assert(stokes == expected);
    }
    assert(!SkarabControl::standardLayout("SKARAB_1S", stokes));
    assert(!SkarabControl::standardLayout("SKARAB_35", stokes));

    assert(SkarabControl::matchesMode("SKARAB_1", 1400, 2048));
    assert(!SkarabControl::matchesMode("SKARAB_1", 1400, 32768));
    assert(SkarabControl::matchesMode("SKARAB_23", 46.875, 32768));
    assert(SkarabControl::matchesMode("SKARAB_34", 16, 65536));
    assert(!SkarabControl::matchesMode("SKARAB_34", 16, 32768));
    assert(SkarabControl::integrationMs(9, .036864, 16, 65536) == 37);
    assert(SkarabControl::integrationMs(24, .000262144, 187.5, 2048) == 1);
    assert(SkarabControl::integrationMs(0, .04, 16, 65536) == 0);
    assert(SkarabControl::integrationMs(9, .04, 16, 65536) == 0);
    using SkarabControl::receiverBand;
    using SkarabControl::frontendCode;
    assert(!receiverBand(false, "KKC") && !receiverBand(true, "KKG"));
    assert(!receiverBand(true, "unknown"));
    for (auto code : {"CCC", "CHC"}) {
        const auto normal = receiverBand(true, frontendCode(true, code, "NORMAL"));
        const auto narrow = receiverBand(true, frontendCode(true, code, "NARROWBANDWIDTH"));
        assert(normal && narrow && !receiverBand(true, frontendCode(true, code, "unknown")));
        assert(normal->matches(100, 800) && !normal->matches(100, 400));
        assert(normal->start(128) == 436 && normal->start(16) == 492);
        assert(narrow->matches(100, 150) && !narrow->matches(100, 800));
        assert(narrow->start(128) == 111 && narrow->start(16) == 167);
        assert(narrow->start(1400) == 0 && narrow->rate(1400) == 2800);
        for (double bw : {750., 640., 512., 375.})
            assert(!narrow->usable(narrow->start(bw), bw));
        assert(narrow->usable(95, 160) && narrow->coverage(95, 160) == 150);
        assert(!narrow->usable(250, 16) && !narrow->usable(0, 100));
        assert(!normal->usable(900, 16) && normal->usable(899, 16));
    }
    const auto kkg = receiverBand(false, "KKG");
    assert(kkg->matches(100, 1936) && !kkg->matches(100, 800));
    assert(kkg->start(23.4375) == 738.28125 && kkg->usable(1384, 16));
    assert(!kkg->usable(1384.1, 16) && !kkg->usable(0, 16));

    const FeedSelection all{7,7}, single{6,6}, central{0,0}, nod{6,2}, mixed{7,1}, invalid{-1,0};
    assert(all.valid(14, true) && all.inputs(14) == 14);
    assert(!all.valid(2, true) && !all.valid(14, false));
    assert(single.valid(14, true) && single.inputs(14) == 2 && single.feed(1) == 6);
    assert(!single.valid(2, false) && central.valid(2, false));
    assert(!single.valid(2, true) && !nod.valid(4, true));
    assert(!mixed.valid(14, true) && !invalid.valid(14, true));
    assert(nod.valid(14, true) && !nod.valid(2, true) && nod.inputs(14) == 4);
    for (long i = 0; i < 14; ++i) {
        assert(all.feed(i) == i / 2);
        assert(all.section(i, true) == i / 2 && all.section(i, false) == i);
    }
    for (long i = 0; i < 4; ++i) assert(nod.feed(i) == (i < 2 ? 6 : 2));
    struct Values : std::vector<double> {
        using std::vector<double>::vector;
        size_t length() const { return size(); }
    };
    SkarabControl::Calibration calibration;
    const FeedSelection reversed{2,6}, withCentral{6,0};
    const Values tsys{530, 1061, 2040, 4084}, ratio{.5, 1, 2, 4};
    assert(calibration.save(nod, 4, tsys, ratio));
    assert(!calibration.save(single, 4, tsys, ratio));
    assert(!calibration.save(invalid, 4, tsys, ratio));
    assert(calibration.save(nod, 4, tsys, ratio));
    assert(calibration.temperature(reversed.physical(0)) == 2040);
    assert(calibration.temperature(reversed.physical(3)) == 1061);
    auto scale = calibration.prepare(nod, false);
    assert(scale.feed == 6 && scale.kelvin(0, 1600) == 800 && scale.kelvin(1, 1610) == 1610);
    auto next = calibration.prepare(reversed, false);
    assert(!scale.valid() && next.feed == 2 && next.kelvin(1, 1210) == 4840);
    calibration.invalidate(12);
    assert(next.valid() && !calibration.valid(12) && calibration.valid(13));
    calibration.invalidate(5);
    assert(!next.valid());
    assert(calibration.save(withCentral, 4, tsys, ratio));
    assert(calibration.prepare(withCentral, false).kelvin(0, 1000) == 2000);
    assert(calibration.save(central, 2, Values{1000, -1}, Values{1, 1}));
    assert(calibration.valid(0) && !calibration.valid(1) && calibration.temperature(1) == -1);
    assert(calibration.prepare(central, true).kelvin(0, 1000) == 1000);
    try { calibration.prepare(central, false); assert(false); }
    catch (const std::runtime_error&) {}
    for (double bad : {0., -1., std::nan(""), std::numeric_limits<double>::infinity()}) {
        assert(calibration.save(nod, 4, tsys, ratio));
        assert(!calibration.save(nod, 4, tsys, Values{1, 2, 3, bad}));
        assert(!calibration.valid(12) && !calibration.valid(5));
    }
    assert(!calibration.save(nod, 4, tsys, Values{1, 2}));
    assert(!calibration.save(nod, 4, Values{1, 2, 3, -1}, ratio));
    assert(!calibration.save(nod, 4, Values{1, 2, 3, std::nan("")}, ratio));
    assert(!calibration.save(nod, 4, Values{1, 2, 3, INFINITY}, ratio));
    using SkarabControl::totalPowerInput;
    Channels feeds, ifs;
    for (long i = 0; i < 14; ++i) {
        feeds.push_back(i / 2);
        ifs.push_back(i % 2);
    }
    const long channels[] = {12, 13, 4, 5};
    for (long i = 0; i < 4; ++i)
        assert(totalPowerInput(14, feeds, ifs, nod.feed(i), i % 2) == channels[i]);
    // The logical input numbers can differ across receivers and stations.
    const Channels reordered{2, 6, 2, 6}, ports{1, 0, 0, 1};
    assert(totalPowerInput(4, reordered, ports, 6, 0) == 1);
    assert(totalPowerInput(4, reordered, ports, 2, 0) == 2);
    assert(totalPowerInput(4, reordered, ports, 0, 0) == -1);
    assert(totalPowerInput(3, reordered, ports, 6, 0) == -1);
    assert(totalPowerInput(4, reordered, ifs, 6, 0) == -1);
    assert(totalPowerInput(4, reordered, Channels{0, 0, 1, 0}, 6, 0) == -1);

    std::cout << "SKARAB backend state tests passed\n";
}
