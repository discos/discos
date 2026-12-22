// No station services. Each line below must use a separate loopback connection.
#include "DMedClient.h"
#include <ace/SOCK_Acceptor.h>
#include <cassert>
#include <iostream>
#include <thread>
#include <vector>

using namespace SkarabControl;
using Step = std::pair<std::string, std::string>;

namespace {
const std::string initial = "ack\n8,8,5,10,2300,6,9,13,35,0,1,0\n";
const std::string leftOnly = "ack\r\n8, 8, 5, 10, 2300, 11, 9, 13, 35, 0, 1, 0\r\n";
const std::string both = "ack\n8,8,5,10,2300,11,9,63,35,0,1,0\n";

void transaction(const char* args, const std::vector<Step>& steps, const char* error = nullptr)
{
    ACE_SOCK_Acceptor listener;
    ACE_INET_Addr address(static_cast<unsigned short>(0), "127.0.0.1");
    assert(listener.open(address) == 0 && listener.get_local_addr(address) == 0);
    std::thread mock([&] {
        for (const auto& step : steps) {
            ACE_SOCK_Stream peer;
            ACE_Time_Value timeout(2);
            assert(listener.accept(peer, nullptr, &timeout) == 0);
            std::string request(step.first.size(), ' ');
            assert(peer.recv_n(&request[0], request.size(), &timeout) == static_cast<ssize_t>(request.size()));
            assert(request == step.first);
            if (step.second == "timeout") {
                std::this_thread::sleep_for(std::chrono::milliseconds(1100));
            } else if (!step.second.empty()) {
                assert(peer.send_n(step.second.data(), step.second.size(), MSG_NOSIGNAL, &timeout)
                       == static_cast<ssize_t>(step.second.size()));
            }
            peer.close();
        }
        listener.close();
    });
    try {
        const auto result = DMedClient("127.0.0.1", address.get_port_number(), true)
                            .apply(DMedChange::parse(args));
        assert(!error);
        assert(result[1] == 4.5 && result[3] == 17.5);
        assert(result[0] == 5.5 && result[2] == (steps.back().second == both ? 31.5 : 6.5));
    } catch (const std::runtime_error& ex) {
        assert(error && std::string(ex.what()).find(error) != std::string::npos);
    }
    mock.join();
}
}

int main()
{
    for (auto args : {"", " ", ",", "0,", "1,L,5", "2,3", "0,X,5", "0,L,1,2",
                      "0,LR,1,-1", "nan", "inf", "0.1", "32", "1.5x", "0,,3"}) {
        try {
            DMedChange::parse(args);
            assert(false);
        } catch (const std::invalid_argument&) {}
    }
    for (int i = 0; i <= 63; ++i) {
        const auto change = DMedChange::parse(std::to_string(i * .5));
        assert(change.left && change.right && change.l == i * .5 && change.r == change.l);
    }
    const auto r = DMedChange::parse("1,7.5");
    assert(!r.left && r.right && r.r == 7.5);
    const auto pair = DMedChange::parse("0,LR,0");
    assert(pair.left && pair.right && pair.l == 0 && pair.r == 0);
    try {
        DMedClient("127.0.0.1", 1, false).apply(r);
        assert(false);
    } catch (const std::runtime_error& ex) {
        assert(std::string(ex.what()).find("disabled") != std::string::npos);
    }

    const Step read{"? 8\n", initial}, l{"A 8 0 5.5\n", "ack\n"}, right{"A 8 2 31.5\n", "ack\n"};
    transaction("0,L,5.5", {read, l, {"? 8\n", leftOnly}});
    transaction("0,5.5", {{"? 8\n", leftOnly}});
    transaction("0,R,31.5", {{"? 8\n", leftOnly}, right, {"? 8\n", both}});
    transaction("0,LR,5.5,31.5", {read, l, right, {"? 8\n", both}});
    transaction("0,LR,5.5,31.5", {read, l, {right.first, "nak\n"}, {"? 8\n", leftOnly}}, "NAK");
    transaction("0,5.5", {read, {l.first, ""}, {"? 8\n", leftOnly}}, "incomplete");
    transaction("0,5.5", {read, {l.first, "timeout"}, {"? 8\n", leftOnly}}, "timed out");
    transaction("0,5.5", {read, l, read}, "verification failed");
    transaction("0,5.5", {read, l, {"? 8\n", "nak\n"}}, "state unknown");
    transaction("0,5.5", {{"? 8\n", "ack\n8,8,5,1\n"}}, "Malformed");
    transaction("0,5.5", {{"? 8\n", "ack\n9,9,5,10,2300,6,9,13,35,0,1,0\n"}}, "Unexpected");
    transaction("0,5.5", {{"? 8\n", "ack\n8,8,5,10,2300,6,9,13,64,0,1,0\n"}}, "Invalid");
    transaction("0,5.5", {{"? 8\n", "ack\n8,9,5,10,2300,6,9,13,35,0,1,0\n"}}, "Unexpected");
    transaction("0,5.5", {read, l, {"? 8\n", "ack\n8,8,5,10,2300,11,8,13,35,0,1,0\n"}}, "verification failed");
    std::cout << "SKARAB DIMED board 8 tests passed\n";
}
