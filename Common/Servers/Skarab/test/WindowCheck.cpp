// Feed the real C++ implementation the expectations derived from the station YAML.
#include "ReceiverWindow.h"
#include "BackendState.h"
#include <iostream>

int main()
{
    bool med;
    std::string code, mode;
    double width, start, rate;
    long bins;
    while (std::cin >> med >> code >> mode >> width >> bins >> start >> rate) {
        const auto band = SkarabControl::receiverBand(med, code);
        if (!band || band->start(width) != start || band->rate(width) != rate ||
            !SkarabControl::matchesMode(mode, width, bins)) {
            std::cerr << "Window mismatch " << code << " " << mode << std::endl;
            return 1;
        }
    }
    return std::cin.eof() ? 0 : 1;
}
