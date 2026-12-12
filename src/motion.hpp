#pragma once
#include <stdint.h>

namespace motion {
constexpr int samples = 52;
constexpr int axes = 6;
constexpr int hop = 13;
constexpr int classes = 4;

enum class Label : uint8_t { Idle, Left, Right, Shake, Unknown };

struct Sample {
    int16_t values[axes];    // ax, ay, az, gx, gy, gz
};

struct Prediction {
    Label label;
    int32_t margin;
};

const char* name(Label label);
Prediction predict(const Sample* window, int32_t* logits = nullptr);

class Stream {
public:
    // Sequence numbers include missed samples; never infer across a gap.
    bool push(uint32_t sequence, const Sample& sample, Prediction& result);

private:
    Sample ring_[samples]{};
    uint32_t last_sequence_ = 0;
    int next_ = 0;
    int size_ = 0;
    int until_inference_ = samples;
};
}
