// Local loopback tests. No ACS services, station configuration or FPGA required.
#include "CommandChannel.h"
#include "Common.h"
#include <ace/SOCK_Acceptor.h>
#include <cassert>
#include <iostream>
#include <thread>

using DiscosBackend::Command;
using SkarabControl::Channel;
using SkarabControl::Error;

namespace {
const unsigned long timeout = 1000000;
const char* greeting = "!version,ok,1.6\r\n";

template<class F>
void expect(Error::Kind kind, F operation, const char* reason = nullptr)
{
    try {
        operation();
    } catch (const Error& error) {
        assert(error.kind == kind);
        if (reason) assert(std::string(error.what()) == reason);
        return;
    }
    assert(false && "command should have failed");
}

void writeLine(ACE_SOCK_Stream& peer, const std::string& line)
{
    const ACE_Time_Value limit(2);
    assert(peer.send_n(line.data(), line.size(), MSG_NOSIGNAL, &limit) == static_cast<ssize_t>(line.size()));
}

void answer(ACE_SOCK_Stream& peer, const std::string& query, const std::string& response)
{
    const ACE_Time_Value limit(2);
    std::string line(query.size(), ' ');
    assert(peer.recv_n(&line[0], line.size(), &limit) == static_cast<ssize_t>(query.size()));
    assert(line == query);
    writeLine(peer, response);
}

template<class Server, class Client>
void loopback(Server server, Client client)
{
    ACE_SOCK_Acceptor listener;
    ACE_INET_Addr address(static_cast<unsigned short>(0), "127.0.0.1");
    assert(listener.open(address) == 0);
    assert(listener.get_local_addr(address) == 0);
    std::thread worker([&] {
        ACE_SOCK_Stream peer;
        ACE_Time_Value limit(2);
        assert(listener.accept(peer, nullptr, &limit) == 0);
        server(peer);
        peer.close();
    });
    client(address.get_port_number());
    worker.join();
    listener.close();
}
} // namespace

int main()
{
    Channel channel;
    auto open = [&](unsigned short port) { channel.open("127.0.0.1", port, timeout, timeout); };
    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, greeting);
        answer(peer, "?set-filename,/data/test.fits\r\n", "!set-filename,fail,File not ready,try later\r\n");
        answer(peer, "?end-schedule\r\n", "!end-schedule,fail\r\n");
        answer(peer, "?freeze-calibration\r\n", "!freeze-calibration,invalid,not configured\r\n");
        answer(peer, "?status\r\n", "!status,ok,17973318128329548,ready,");
        writeLine(peer, "1\r\n");
        answer(peer, "?get-configuration\r\n", "!get-configuration,ok,SKARAB_1\r\n");
        answer(peer, "?time\r\n", "!time,ok,17973318128329548\r\n");
        answer(peer, "?get-tpi,0,0\r\n", "!get-tpi,ok,1,2,3,4\r\n");
        answer(peer, "?get-rms\r\n", "!get-rms,ok,0.5,2\r\n");
        answer(peer, "?stop\r\n", "!stop,ok\r\n");
    }, [&](unsigned short port) {
        open(port);
        for (const std::string& invalid : std::vector<std::string>{"", "a,b", "a\r\nb", std::string(SENDBUFFERSIZE, 'a')})
            expect(Error::BadRequest, [&] { channel.exchange(Command::setFilename(invalid), timeout); });
        expect(Error::Rejected, [&] { channel.exchange(Command::setFilename("/data/test.fits"), timeout); },
               "fail: File not ready,try later");
        expect(Error::Rejected, [&] { channel.exchange(Command::endSchedule(), timeout); }, "fail");
        expect(Error::Rejected, [&] { channel.exchange(Command::freezeCalibration(), timeout); },
               "invalid: not configured");
        assert(channel.exchange(Command::status(), timeout).acquiring);
        assert(channel.exchange(Command::getConfiguration(), timeout).fields.at(0) == "SKARAB_1");
        assert(channel.exchange(Command::time(), timeout).unixTicks == 17973318128329548ULL);
        assert(channel.exchange(Command::getTpi(), timeout, 4).samples == std::vector<double>({1,2,3,4}));
        assert(channel.exchange(Command::getRms(), timeout, 2).samples.at(0) == 0.5);
        channel.exchange(Command::stop(), timeout);
    });
    channel.close();

    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, "!version,ok,1.2\r\n");
        answer(peer, "?status\r\n", "!status,ok,1797498732.9052184,ok,0\r\n");
        answer(peer, "?time\r\n", "!time,ok,1797498733.4058065\r\n");
        answer(peer, "?time\r\n", "!time,ok,1797498734.5\r\n");
        answer(peer, "?time\r\n", "!time,ok,1797498734.000000199\r\n");
    }, [&](unsigned short port) {
        open(port);
        const auto status = channel.exchange(Command::status(), timeout);
        assert(!status.acquiring && status.fields.at(1) == "ok");
        assert(status.unixTicks == 17974987329052184ULL);
        assert(channel.exchange(Command::time(), timeout).unixTicks == 17974987334058065ULL);
        assert(channel.exchange(Command::time(), timeout).unixTicks == 17974987345000000ULL);
        assert(channel.exchange(Command::time(), timeout).unixTicks == 17974987340000001ULL);
    });
    channel.close();

    for (bool legacy : {false, true}) {
        loopback([&](ACE_SOCK_Stream& peer) {
            writeLine(peer, legacy ? "!version,ok,1.2\r\n" : greeting);
            answer(peer, "?get-calibration-data,6\r\n", legacy ?
                   "!get-calibration-data,ok,1600,1610\r\n" :
                   "!get-calibration-data,ok,17973318128329548,1600,1610\r\n");
        }, [&](unsigned short port) {
            open(port);
            const auto response = channel.exchange(Command::getCalibrationData(6), timeout);
            assert(response.samples == std::vector<double>({1600, 1610}));
            assert(response.unixTicks == (legacy ? 0 : 17973318128329548ULL));
        });
        channel.close();
    }

    // Before set-enable and after end-schedule the frontend returns all
    // configured boards. Nodding must preserve feed order and IF adjacency.
    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, greeting);
        answer(peer, "?get-rms\r\n", "!get-rms,ok,0,1,10,11,20,21,30,31,40,41,50,51,60,61\r\n");
        answer(peer, "?set-enable,6,2\r\n", "!set-enable,ok\r\n");
        answer(peer, "?get-tpi,0,0\r\n", "!get-tpi,ok,60,61,20,21\r\n");
        answer(peer, "?get-rms\r\n", "!get-rms,ok,60,61,20,21\r\n");
        answer(peer, "?set-enable,2,2\r\n", "!set-enable,ok\r\n");
        answer(peer, "?get-rms\r\n", "!get-rms,ok,20,21\r\n");
        answer(peer, "?end-schedule\r\n", "!end-schedule,ok\r\n");
        answer(peer, "?get-tpi,0,0\r\n", "!get-tpi,ok,0,1,10,11,20,21,30,31,40,41,50,51,60,61\r\n");
    }, [&](unsigned short port) {
        open(port);
        const std::vector<double> all{0,1,10,11,20,21,30,31,40,41,50,51,60,61};
        const std::vector<double> nod{60,61,20,21};
        assert(channel.exchange(Command::getRms(), timeout, 14).samples == all);
        channel.exchange(Command::setEnable(6,2), timeout);
        assert(channel.exchange(Command::getTpi(), timeout, 4).samples == nod);
        assert(channel.exchange(Command::getRms(), timeout, 4).samples == nod);
        channel.exchange(Command::setEnable(2,2), timeout);
        assert(channel.exchange(Command::getRms(), timeout, 2).samples.at(1) == 21);
        channel.exchange(Command::endSchedule(), timeout);
        assert(channel.exchange(Command::getTpi(), timeout, 14).samples == all);
    });
    channel.close();

    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, greeting);
        answer(peer, "?get-integration\r\n", "!get-integration,ok,9,0.036864\r\n");
        answer(peer, "?get-ddcoffset\r\n", "!get-ddcoffset,ok,-2.5e-5\r\n");
    }, [&](unsigned short port) {
        open(port);
        assert(!channel.legacySimulator());
        const auto result = channel.exchange(Command::getIntegration(), timeout);
        assert(result.accumulations == 9 && result.seconds == .036864);
        const DiscosBackend::Message ddc(DiscosBackend::REQUEST, "get-ddcoffset");
        assert(channel.exchange(ddc, timeout).ddcOffsetMHz == -2.5e-5);
    });
    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, "!version,ok,1.2\r\n");
    }, [&](unsigned short port) {
        open(port);
        assert(channel.legacySimulator());
    });
    channel.close();

    auto badReply = [&](DiscosBackend::Message request, std::string wire, Error::Kind kind) {
        loopback([&](ACE_SOCK_Stream& peer) {
            writeLine(peer, greeting);
            answer(peer, request.toString(true), wire);
        }, [&](unsigned short port) {
            open(port);
            expect(kind, [&] { channel.exchange(request, timeout, 2); });
            assert(!channel.connected());
        });
    };
    for (const char* invalid : {"9", "9,0", "0,0.001", "-1,1", "4294967296,1", "2.5,1", "9,nan", "9,.04,2"})
        badReply(Command::getIntegration(), std::string("!get-integration,ok,") + invalid + "\r\n", Error::Malformed);
    badReply(DiscosBackend::Message(DiscosBackend::REQUEST, "get-ddcoffset"),
             "!get-ddcoffset,ok,nan\r\n", Error::Malformed);
    for (const char* invalid : {".5", "1.", "1.2.3", "-1.0", "1.0000000x", "0.0", "1844674407370.9551616"})
        badReply(Command::time(), std::string("!time,ok,") + invalid + "\r\n", Error::Malformed);
    badReply(Command::status(), "!status,ok,1.2x,ok,0\r\n", Error::Malformed);
    badReply(Command::time(), "!time,ok,18446744073709551616\r\n", Error::Malformed);
    badReply(Command::status(), "!status,ok,100,ready,abc\r\n", Error::Malformed);
    badReply(Command::getRms(), "!get-rms,ok,1,2x\r\n", Error::Malformed);
    badReply(Command::getRms(), "!get-rms,ok,1,nan\r\n", Error::Malformed);
    for (auto fields : {"1", "1,2,3", "1,", ",2", "1,,2", "1,nan", "inf,1", "-1,2", "1,2,"}) {
        badReply(Command::getTpi(), std::string("!get-tpi,ok,") + fields + "\r\n", Error::Malformed);
        badReply(Command::getRms(), std::string("!get-rms,ok,") + fields + "\r\n", Error::Malformed);
    }
    for (auto fields : {"10,20", "17973318128329548,10", "0,1,2", "1.1,1,2", "1,1,-1",
                        "1,nan,3", "1,inf,2", "2,3,", "1,2,3,4"})
        badReply(Command::getCalibrationData(0), std::string("!get-calibration-data,ok,") +
                 fields + "\r\n", Error::Malformed);
    badReply(Command::getTpi(), "!get-tpi,ok,1,2", Error::Connection);
    badReply(Command::getTpi(), "!get-tpi,ok,1\r\n", Error::Malformed);
    badReply(Command::getTpi(), "!get-tpi,ok,1,2,3\r\n", Error::Malformed);
    badReply(Command::getTpi(), "!get-tpi,ok,-1,2\r\n", Error::Malformed);
    badReply(Command::status(), "!version,ok,1.6\r\n", Error::Mismatch);
    badReply(Command::status(), "!status,ok,100,ready,0\n", Error::Malformed);
    badReply(Command::status(), "?status\r\n", Error::Malformed);
    badReply(Command::status(), "!status,ok,100, ,0\r\n", Error::Malformed);
    badReply(Command::status(), "!undefined,invalid,unknown command\r\n", Error::Mismatch);
    badReply(Command::status(), "!status,bad\r\n", Error::Malformed);
    badReply(Command::status(), std::string(RECBUFFERSIZE, 'a'), Error::Malformed);
    badReply(Command::status(), "!status,ok,", Error::Connection);

    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, "!status,ok,10,ready,0\r\n");
    }, [&](unsigned short port) {
        expect(Error::Mismatch, [&] { open(port); });
        assert(!channel.connected());
    });
    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, greeting);
        answer(peer, "?start\r\n", "!start,");
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }, [&](unsigned short port) {
        open(port);
        expect(Error::Timeout, [&] { channel.exchange(Command::start(), 50000); });
        assert(!channel.connected());
    });
    // The following connection must consume its own greeting and never replay start.
    loopback([](ACE_SOCK_Stream& peer) {
        writeLine(peer, greeting);
        answer(peer, "?status\r\n", "!status,ok,123,error,0\r\n");
    }, [&](unsigned short port) {
        open(port);
        const auto status = channel.exchange(Command::status(), timeout);
        assert(!status.acquiring && status.fields.at(1) == "error");
    });
    std::cout << "SKARAB command channel tests passed\n";
}
