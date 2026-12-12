#include "motion.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

void require(bool outcome, const char* message) {
    if (!outcome) throw std::runtime_error(message);
}

void stream_test() {
    motion::Stream stream;
    motion::Sample flat{};
    motion::Prediction result{};
    uint32_t seq = UINT32_MAX - 20;
    for (int i = 0; i < motion::samples; ++i) {
        require(stream.push(seq++, flat, result) == (i == motion::samples - 1), "unexpected first-window cadence");
    }
    for (int i = 0; i < motion::hop; ++i) {
        require(stream.push(seq++, flat, result) == (i == motion::hop - 1), "unexpected sliding cadence");
    }
    ++seq;
    for (int i = 0; i < motion::samples; ++i) {
        require(stream.push(seq++, flat, result) == (i == motion::samples - 1), "window crossed a sequence gap");
    }
}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "expected parity fixture path");
        std::ifstream fixture(argv[1]);
        require(static_cast<bool>(fixture), "fixture not found");
        unsigned count = 0;
        motion::Sample window[motion::samples]{};
        while (fixture >> window[0].values[0]) {
            for (int t = 0; t < motion::samples; ++t) {
                for (int a = (t == 0 ? 1 : 0); a < motion::axes; ++a)
                    require(static_cast<bool>(fixture >> window[t].values[a]), "truncated sensor data");
            }
            int32_t actual[motion::classes];
            const auto prediction = motion::predict(window, actual);
            for (auto score : actual) {
                int32_t expected = 0;
                require(static_cast<bool>(fixture >> expected) && score == expected, "C++/Python score mismatch");
            }
            int label = -1;
            require(static_cast<bool>(fixture >> label) && static_cast<int>(prediction.label) == label, "C++/Python label mismatch");
            ++count;
        }
        require(count > 0, "no parity examples");
        stream_test();
        std::cout << "PASS: Python/C++ fixed-point logits and labels, " << count
                  << " windows; sliding hop, gap reset and sequence wrap.\n";
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
