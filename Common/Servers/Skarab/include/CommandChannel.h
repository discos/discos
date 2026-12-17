#ifndef SKARAB_COMMAND_CHANNEL_H
#define SKARAB_COMMAND_CHANNEL_H

#include <ace/SOCK_Stream.h>
#include <DiscosBackendProtocol>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace SkarabControl {

class Error : public std::runtime_error {
public:
    enum Kind { Connection, Timeout, Socket, Malformed, Mismatch, Rejected, BadRequest };
    Error(Kind kind, const std::string& reason) : std::runtime_error(reason), kind(kind) {}
    const Kind kind;
};

struct Reply {
    std::vector<std::string> fields;
    std::vector<double> samples;
    std::uint64_t unixTicks = 0;
    bool acquiring = false;
};

// One outstanding request at a time, serialized by CCommandLine's secure area.
class Channel {
public:
    Channel() = default;
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    ~Channel() { close(); }
    bool connected() const { return socket.get_handle() != ACE_INVALID_HANDLE; }
    void close() { if (connected()) socket.close(); }
    void open(const char* host, unsigned short port, unsigned long connectUs, unsigned long commandUs);
    Reply exchange(DiscosBackend::Message request, unsigned long commandUs, size_t inputs = 0);

private:
    typedef std::chrono::steady_clock Clock;
    ACE_SOCK_Stream socket;
    Reply receive(DiscosBackend::Message request, Clock::time_point deadline, size_t inputs);
};

} // namespace SkarabControl

#endif
