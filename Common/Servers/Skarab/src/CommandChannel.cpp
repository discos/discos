#include "CommandChannel.h"
#include "Common.h"
#include <ace/SOCK_Connector.h>
#include <cerrno>
#include <cmath>
#include <sstream>
#include <locale>
#include <system_error>

namespace SkarabControl {
namespace {

ACE_Time_Value remaining(std::chrono::steady_clock::time_point deadline)
{
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
        deadline - std::chrono::steady_clock::now()).count();
    if (us <= 0) throw Error(Error::Timeout, "command deadline expired");
    return ACE_Time_Value(us / 1000000, us % 1000000);
}

Error transportError(const char* operation, int code, Error::Kind kind)
{
    if (code == ETIME || code == ETIMEDOUT) kind = Error::Timeout;
    return Error(kind, std::string(operation) + " - " + std::system_category().message(code));
}

template <typename T>
T number(const std::string& field)
{
    T value;
    std::istringstream input(field);
    input.imbue(std::locale::classic());
    if (!(input >> value) || !(input >> std::ws).eof())
        throw Error(Error::Malformed, "invalid numeric field: " + field);
    return value;
}

std::uint64_t parseUnixTicks(const std::string& field)
{
    // Hardware returns integer 100 ns ticks. The DISCOS simulator sends
    // decimal Unix seconds. Keep the conversion exact without using double.
    const size_t dot = field.find('.');
    std::string digits = field;
    if (dot != std::string::npos) {
        if (dot == 0 || dot + 1 == field.size())
            throw Error(Error::Malformed, "invalid decimal timestamp");
        digits.erase(dot, 1);
    }
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
        throw Error(Error::Malformed, "invalid timestamp");
    // Pad short fractions and discard only digits below 100 ns resolution.
    if (dot != std::string::npos) digits.resize(dot + 7, '0');
    const auto ticks = number<std::uint64_t>(digits);
    if (!ticks) throw Error(Error::Malformed, "zero timestamp");
    return ticks;
}

Reply decode(const std::string& line, DiscosBackend::Message request, size_t inputs, bool legacy)
{
    if (line.empty() || line[0] != '!') throw Error(Error::Malformed, "expected a reply");
    // The shared Message constructor strips one trailing byte when terminator=true.
    DiscosBackend::Message message(line.substr(0, line.size() - 1), true);
    message.validate();
    const bool matches = message.is_valid_reply_for(request);

    Reply result;
    result.fields = message.get_arguments();
    const auto& fields = result.fields;
    if (!message.is_success_reply()) {
        std::string reason = message.get_code() == DiscosBackend::INVALID ? "invalid" : "fail";
        for (size_t i = 0; i < fields.size(); ++i)
            reason += (i == 0 ? ": " : ",") + fields[i];
        if (!matches) throw Error(Error::Mismatch, "unexpected reply " + message.get_name() + ": " + reason);
        throw Error(Error::Rejected, reason);
    }
    if (!matches) throw Error(Error::Mismatch, "unexpected reply " + message.get_name());

    const std::string name = request.get_name();
    if (name == "version" || name == "get-configuration") {
        if (fields.size() != 1 || fields[0].find_first_not_of(" \t") == std::string::npos)
            throw Error(Error::Malformed, "expected one non-empty value");
    } else if (name == "time" || name == "status") {
        if (fields.size() != (name == "time" ? 1u : 3u))
            throw Error(Error::Malformed, "invalid time or status fields");
        result.unixTicks = parseUnixTicks(fields[0]);
        if (name == "status") {
            if (fields[1].find_first_not_of(" \t") == std::string::npos || (fields[2] != "0" && fields[2] != "1"))
                throw Error(Error::Malformed, "invalid status or acquiring flag");
            result.acquiring = fields[2] == "1";
        }
    } else if (name == "get-integration") {
        if (fields.size() != 2 || fields[0].find_first_not_of("0123456789") != std::string::npos)
            throw Error(Error::Malformed, "expected acc_len and effective seconds");
        result.accumulations = number<std::uint32_t>(fields[0]);
        result.seconds = number<double>(fields[1]);
        if (!result.accumulations || !std::isfinite(result.seconds) || result.seconds <= 0)
            throw Error(Error::Malformed, "invalid accumulation length or integration time");
    } else if (name == "get-ddcoffset") {
        if (fields.size() != 1)
            throw Error(Error::Malformed, "expected one DDC residual in MHz");
        result.ddcOffsetMHz = number<double>(fields[0]);
        if (!std::isfinite(result.ddcOffsetMHz))
            throw Error(Error::Malformed, "non-finite DDC residual in MHz");
    } else if (name == "get-tpi" || name == "get-rms" || name == "get-calibration-data") {
        const bool pointing = name == "get-calibration-data";
        const size_t first = pointing && !legacy ? 1 : 0;
        if (pointing) inputs = 2;
        if (!inputs || fields.size() != inputs + first)
            throw Error(Error::Malformed, "expected " + std::to_string(inputs) +
                        " samples, got " + std::to_string(fields.size()) + " fields");
        if (first) {
            if (fields[0].find_first_not_of("0123456789") != std::string::npos)
                throw Error(Error::Malformed, "expected Unix ticks before pointing powers");
            result.unixTicks = parseUnixTicks(fields[0]);
        }
        for (size_t i = first; i < fields.size(); ++i) {
            const auto& field = fields[i];
            const double value = number<double>(field);
            if (!std::isfinite(value) || value < 0)
                throw Error(Error::Malformed, "invalid power or RMS: " + field);
            result.samples.push_back(value);
        }
    }
    return result;
}

} // namespace

Reply Channel::receive(DiscosBackend::Message request, Clock::time_point deadline, size_t inputs)
{
    std::string line;
    while (line.size() < RECBUFFERSIZE) {
        char ch;
        const ACE_Time_Value timeout = remaining(deadline);
        const ssize_t count = socket.recv(&ch, 1, &timeout);
        if (count < 0) throw transportError("receive", errno, Error::Socket);
        if (!count) throw Error(Error::Connection, "peer closed the connection");
        if (ch == '\0' || (!line.empty() && line.back() == '\r' && ch != '\n'))
            throw Error(Error::Malformed, "invalid character in reply");
        if (ch == '\n' && (line.empty() || line.back() != '\r'))
            throw Error(Error::Malformed, "missing CR before LF");
        line += ch;
        if (ch == '\n') {
            try {
                return decode(line, request, inputs, legacySimulator());
            } catch (const DiscosBackend::BackendProtocolError& ex) {
                throw Error(Error::Malformed, ex.what());
            }
        }
    }
    throw Error(Error::Malformed, "reply exceeds receive limit");
}

void Channel::open(const char* host, unsigned short port, unsigned long connectUs, unsigned long commandUs)
{
    close();
    try {
        ACE_INET_Addr address;
        if (address.set(port, host) < 0)
            throw Error(Error::Connection, "invalid backend address");
        ACE_SOCK_Connector connector;
        const ACE_Time_Value timeout(connectUs / 1000000, connectUs % 1000000);
        if (connector.connect(socket, address, &timeout) < 0)
            throw transportError("connect", errno, Error::Connection);
        version = receive(DiscosBackend::Command::version(), Clock::now() + std::chrono::microseconds(commandUs), 0).fields[0];
    } catch (...) {
        close();
        throw;
    }
}

Reply Channel::exchange(DiscosBackend::Message request, unsigned long commandUs, size_t inputs)
{
    for (const auto& field : request.get_arguments()) {
        if (field.empty() || field.find_first_of(",\r\n\0", 0, 4) != std::string::npos)
            throw Error(Error::BadRequest, "empty argument or protocol separator in argument");
    }
    const std::string line = request.toString(true);
    if (line.size() > SENDBUFFERSIZE)
        throw Error(Error::BadRequest, "request exceeds send limit");
    if (!connected()) throw Error(Error::Connection, "command socket is closed");

    // A single deadline covers all partial writes and reads. Never replay a command.
    const auto deadline = Clock::now() + std::chrono::microseconds(commandUs);
    try {
        size_t sent = 0;
        while (sent < line.size()) {
            const ACE_Time_Value timeout = remaining(deadline);
            const ssize_t count = socket.send(line.data() + sent, line.size() - sent, MSG_NOSIGNAL, &timeout);
            if (count < 0) throw transportError("send", errno, Error::Socket);
            if (!count) throw Error(Error::Connection, "peer closed the connection");
            sent += count;
        }
        return receive(request, deadline, inputs);
    } catch (const Error& ex) {
        // Only a complete, matching negative response is safe to continue after.
        if (ex.kind != Error::Rejected) close();
        throw;
    }
}

} // namespace SkarabControl
