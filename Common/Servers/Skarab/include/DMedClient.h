#ifndef SKARAB_DMED_CLIENT_H
#define SKARAB_DMED_CLIENT_H

#include <array>
#include <string>

namespace SkarabControl {

// All four values are read back, but only L and R on board 8 are writable.
using DMedLevels = std::array<double, 4>;
struct DMedChange {
    bool left, right;
    double l, r;
    static DMedChange parse(const std::string& args);
    void validate() const;
};

class DMedClient {
public:
    DMedClient(const std::string& host, unsigned short port, bool writable);
    DMedLevels read() const;
    DMedLevels apply(const DMedChange& change) const;
    static constexpr int left = 0;
    static constexpr int right = 2;

private:
    std::string exchange(const std::string& request, bool status) const;
    std::string host;
    unsigned short port;
    bool writable;
};

} // namespace SkarabControl
#endif
