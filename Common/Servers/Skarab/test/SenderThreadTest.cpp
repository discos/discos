// Compile the actual sender with only ACS services and the BulkData sink stubbed.
// The temporary include directory is private to this test (run-sender.sh).
#include <ace/Message_Block.h>
#include <ace/SOCK_Acceptor.h>
#include <ace/SString.h>
#include <cassert>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

#define AUTO_TRACE(...)
#define ACS_LOG(...)
#define _IRA_LOGFILTER_IMPORT
#define _IRA_LOGFILTER_LOG(level, routine, message) ((void)(message))
#define ACSTIME2UNIXEPOCHOFFSET 122192928000000000ULL
namespace ACS {
using Time = unsigned long long;
using TimeInterval = Time;
struct ThreadBase {
    enum { defaultResponseTime = 0, defaultSleepTime = 0 };
};
struct Thread : ThreadBase {
    Thread(const ACE_CString&, TimeInterval, TimeInterval) {}
};
}
namespace IRA {
struct CIRATools {
    static ACS::Time getACSTime() {
        return ACSTIME2UNIXEPOCHOFFSET + std::chrono::duration_cast<
            std::chrono::duration<ACS::Time, std::ratio<1, 10000000>>>(
                std::chrono::system_clock::now().time_since_epoch()).count();
    }
};
}
namespace Backends {
struct TMainHeader { long beams, sections; };
struct TSectionHeader { long feed, inputs, IF[2], id; };
struct TDumpHeader { ACS::Time time; long dumpSize; };
}

struct CConfiguration {
    unsigned short port;
    unsigned short getPort() const { return port; }
    const char* getAddress() const { return "127.0.0.1"; }
};
struct SkarabImpl {
    long feed = -1;
    long inputs = 0;
    std::vector<double> samples;
    SkarabImpl* getSender() { return this; }
    void startSend(int, const char* buffer, size_t size) {
        Backends::TMainHeader main;
        memcpy(&main, buffer, sizeof(main));
        assert(main.beams == 1 && size == sizeof(main) + main.sections * sizeof(Backends::TSectionHeader));
        inputs = main.sections;
        for (long i = 0; i < inputs; ++i) {
            Backends::TSectionHeader section;
            memcpy(&section, buffer + sizeof(main) + i * sizeof(section), sizeof(section));
            assert(section.id == i && section.IF[0] == i && section.inputs == 1);
            assert(section.feed == feed);
        }
    }
    void sendData(int, ACE_Message_Block* dump) {
        Backends::TDumpHeader h;
        memcpy(&h, dump->rd_ptr(), sizeof(h));
        assert(h.dumpSize == long(sizeof(double)) * inputs && dump->length() == sizeof(h) + h.dumpSize);
        samples.resize(inputs);
        memcpy(samples.data(), dump->rd_ptr() + sizeof(h), h.dumpSize);
    }
};
#include "../src/SenderThread.cpp"

struct Values : std::vector<double> {
    using std::vector<double>::vector;
    size_t length() const { return size(); }
};

void testFeed(SkarabControl::FeedSelection selected, long expected, bool stokes, bool swapped = false)
{
    ACE_SOCK_Acceptor listener;
    ACE_INET_Addr address(static_cast<unsigned short>(0), "127.0.0.1");
    assert(listener.open(address) == 0 && listener.get_local_addr(address) == 0);
    CConfiguration config{address.get_port_number()};
    SkarabImpl sink;
    sink.feed = expected;
    CSenderThread::TSenderParameter parameters{&sink, &config};
    CSenderThread sender("test", &parameters);
    SkarabControl::Calibration calibration;
    assert(calibration.save(selected, 4, Values{100, 200, 300, 400}, Values{.5, 2, .75, 4}));
    const long count = stokes ? 2 : 4;
    Backends::TMainHeader header{2, count};
    Backends::TSectionHeader sections[4] = {};
    for (long i = 0; i < count; ++i) {
        const long input = stokes ? 2*i : i;
        sections[i] = {selected.feed(input), 1, {selected.chain(input), 0}, i};
    }
    auto scale = calibration.prepare(selected, stokes);
    scale.context = {{stokes ? "SKARAB_33" : "SKARAB_34", "KKG", 742, 16, 16,
                      stokes ? 32768 : 65536, stokes ? 3 : 0, false}, true, selected, 4, false};
    sender.preparePointing(header, sections, scale);
    assert(sink.inputs == (stokes ? 1 : 2));
    std::thread worker([&] {
        ACE_SOCK_Stream peer;
        ACE_Time_Value timeout(2);
        assert(listener.accept(peer, nullptr, &timeout) == 0);
        auto send = [&](const std::string& msg) {
            assert(peer.send_n(msg.data(), msg.size(), MSG_NOSIGNAL, &timeout) == ssize_t(msg.size()));
        };
        send("!version,ok,1.6.3\r\n");
        auto receive = [&](const std::string& query) {
            std::string input(query.size(), ' ');
            assert(peer.recv_n(&input[0], input.size(), &timeout) == ssize_t(query.size()));
            assert(input == query);
        };
        receive("?get-section\r\n");
        send(stokes ? "!get-section,ok,SKARAB_33,KKG,742,16,16,32768,3,auto,valid\r\n"
                    : "!get-section,ok,SKARAB_34,KKG,742,16,16,65536,0,auto,valid\r\n");
        receive("?get-enabled-feeds\r\n");
        send("!get-enabled-feeds,ok,1,2," + std::to_string(swapped ? selected.second : selected.first)
             + "," + std::to_string(swapped ? selected.first : selected.second) + "\r\n");
        if (swapped) {
            char byte;
            assert(peer.recv(&byte, 1, &timeout) == 0);
        } else {
            // Both samples must share one verified connection.
            for (int i = 0; i < 2; ++i) {
                receive("?get-calibration-data," + std::to_string(expected) + "\r\n");
                const auto now = IRA::CIRATools::getACSTime() - ACSTIME2UNIXEPOCHOFFSET;
                send("!get-calibration-data,ok," + std::to_string(now) + ",1600,1610\r\n");
            }
        }
        peer.close();
    });
    sender.startPointing(0);
    sender.runLoop();
    sender.runLoop();
    worker.join();
    if (swapped) {
        assert(sink.samples.empty() && !scale.valid() && !calibration.populated());
        assert(calibration.temperature(12) == 0 && !calibration.valid(4));
        calibration.revoke();
        assert(!calibration.populated());
        listener.close();
        return;
    }
    assert(sink.samples.at(0) == (expected == selected.first ? 800 : 1200));
    if (!stokes) assert(sink.samples.at(1) == (expected == selected.first ? 3220 : 6440));
    sink.samples.clear();
    calibration.invalidate(2 * expected);
    sender.runLoop();
    assert(sink.samples.empty());
    sender.stopPointing();
    listener.close();
}

int main()
{
    testFeed({6, 2}, 6, false);
    testFeed({2, 6}, 2, false);
    testFeed({6, 0}, 0, false);
    testFeed({6, 0}, 0, true);
    testFeed({6, 2}, 6, true, true);
    std::cout << "SKARAB pointing sender tests passed\n";
}
