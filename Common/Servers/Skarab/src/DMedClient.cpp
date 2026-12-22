#include "DMedClient.h"
#include <ace/SOCK_Connector.h>
#include <ace/SOCK_Stream.h>
#include <chrono>
#include <cmath>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace SkarabControl {
namespace {

double level(const std::string& token)
{
    std::istringstream input(token);
    input.imbue(std::locale::classic());
    double value;
    if (!(input >> value) || !(input >> std::ws).eof())
        throw std::invalid_argument("Invalid DIMED attenuation");
    return value;
}

bool valid(double value)
{
    return std::isfinite(value) && value >= 0 && value <= 31.5 &&
           2 * value == std::floor(2 * value);
}

std::string levels(const DMedLevels& values)
{
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    for (double value : values) stream << ' ' << value;
    return stream.str();
}

struct Connection {
    ACE_SOCK_Stream socket;
    ~Connection() { socket.close(); }
};

} // namespace

void DMedChange::validate() const
{
    if ((!left && !right) || (left && !valid(l)) || (right && !valid(r)))
        throw std::invalid_argument("DIMED board 8 requires 0..31.5 dB in 0.5 dB steps");
}

DMedChange DMedChange::parse(const std::string& args)
{
    std::vector<std::string> tokens;
    std::istringstream input(args);
    std::string word;
    if (args.empty() || args.back() == ',') throw std::invalid_argument("Missing DIMED argument");
    while (std::getline(input, word, ',')) {
        auto first = word.find_first_not_of(" \t");
        if (first == std::string::npos) throw std::invalid_argument("Empty DIMED argument");
        tokens.push_back(word.substr(first, word.find_last_not_of(" \t") - first + 1));
    }
    DMedChange change{};
    if (tokens.size() == 1) {
        const double both = level(tokens[0]);
        change = {true, true, both, both};
    } else if (tokens.size() == 2 && (tokens[0] == "0" || tokens[0] == "1")) {
        const double single = level(tokens[1]);
        change = {tokens[0] == "0", tokens[0] == "1", single, single};
    } else if (tokens.size() == 3 && tokens[0] == "0" &&
               (tokens[1] == "L" || tokens[1] == "R" || tokens[1] == "LR")) {
        const double value = level(tokens[2]);
        change = {tokens[1] != "R", tokens[1] != "L", value, value};
    } else if (tokens.size() == 4 && tokens[0] == "0" && tokens[1] == "LR") {
        change = {true, true, level(tokens[2]), level(tokens[3])};
    } else {
        throw std::invalid_argument("DIMED expects input 0/1 or feed 0 and polarization L/R/LR");
    }
    change.validate();
    return change;
}

DMedClient::DMedClient(const std::string& address, unsigned short number, bool enabled)
    : host(address), port(number), writable(enabled)
{
}

// One connection per command, like MedicinaPyDMed. Never replay a write.
std::string DMedClient::exchange(const std::string& request, bool status) const
{
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(1);
    auto remaining = [&]() {
        auto us = std::chrono::duration_cast<std::chrono::microseconds>(deadline - Clock::now()).count();
        if (us <= 0) throw std::runtime_error("DIMED deadline expired");
        return ACE_Time_Value(us / 1000000, us % 1000000);
    };
    ACE_INET_Addr address;
    if (address.set(port, host.c_str()) < 0) throw std::runtime_error("Invalid DIMED endpoint");
    Connection connection;
    ACE_SOCK_Connector connector;
    auto timeout = remaining();
    if (connector.connect(connection.socket, address, &timeout) < 0)
        throw std::runtime_error("DIMED connect failed or timed out");
    timeout = remaining();
    if (connection.socket.send_n(request.data(), request.size(), MSG_NOSIGNAL, &timeout)
        != static_cast<ssize_t>(request.size()))
        throw std::runtime_error("DIMED send failed or timed out");
    auto line = [&]() {
        std::string response;
        while (response.size() < 256) {
            char ch;
            timeout = remaining();
            if (connection.socket.recv(&ch, 1, &timeout) != 1)
                throw std::runtime_error("DIMED reply incomplete or timed out");
            if (ch == '\n') {
                if (!response.empty() && response.back() == '\r') response.pop_back();
                return response;
            }
            if (ch == '\0') throw std::runtime_error("Invalid DIMED reply");
            response += ch;
        }
        throw std::runtime_error("Oversized DIMED reply");
    };
    const auto ack = line();
    if (ack != "ack") throw std::runtime_error(ack == "nak" ? "DIMED NAK" : "Missing DIMED ACK");
    return status ? line() : ack;
}

DMedLevels DMedClient::read() const
{
    // IFD status: slot, address, type, reference, LO, four half-dB counts,
    // flags, error, lock. Reject unknown layouts instead of guessing units.
    std::istringstream stream(exchange("? 8\n", true));
    stream.imbue(std::locale::classic());
    int fields[12];
    for (int i = 0; i < 12; ++i) {
        char sep;
        if ((i && (!(stream >> sep) || sep != ',')) || !(stream >> fields[i]))
            throw std::runtime_error("Malformed DIMED status");
    }
    if (!(stream >> std::ws).eof() || fields[0] != 8 || fields[1] != 8 || fields[2] != 5)
        throw std::runtime_error("Unexpected DIMED slot, address, board type or status length");
    DMedLevels result;
    for (int i = 0; i < 4; ++i) {
        result[i] = fields[5 + i] * 0.5;
        if (!valid(result[i])) throw std::runtime_error("Invalid DIMED attenuator readback");
    }
    return result;
}

DMedLevels DMedClient::apply(const DMedChange& change) const
{
    change.validate();
    if (!writable) throw std::runtime_error("DIMED writes disabled in SKARAB CDB");
    const auto before = read();
    auto expected = before;
    if (change.left) expected[left] = change.l;
    if (change.right) expected[right] = change.r;
    if (before == expected) return before;

    std::string failure;
    try {
        for (int id : {left, right}) {
            if (expected[id] == before[id]) continue;
            std::ostringstream command;
            command.imbue(std::locale::classic());
            command << "A 8 " << id << ' ' << expected[id] << '\n';
            exchange(command.str(), false);
        }
    } catch (const std::runtime_error& ex) {
        failure = ex.what();
    }
    // A lost ACK can mean a partial change. Do not retry or undo other clients' settings.
    DMedLevels actual;
    try {
        actual = read();
    } catch (const std::runtime_error& ex) {
        throw std::runtime_error(failure + " DIMED state unknown after write: " + ex.what());
    }
    if (!failure.empty() || actual != expected)
        throw std::runtime_error(failure + " DIMED verification failed, expected" +
                                 levels(expected) + ", observed" + levels(actual));
    return actual;
}

} // namespace SkarabControl
