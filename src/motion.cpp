#include "motion.hpp"
#include "model.hpp"

namespace motion {
namespace {
int32_t raw_to_input(int32_t value) {
    value /= 256;  // signed truncation towards zero, matching the trainer
    return value < -127 ? -127 : (value > 127 ? 127 : value);
}

int32_t relu_requant(int32_t accumulator) {
    if (accumulator <= 0) return 0;
    const int32_t quantized = (accumulator + (1 << (model::conv_shift - 1))) >> model::conv_shift;
    return quantized > 127 ? 127 : quantized;
}
}

const char* name(Label label) {
    constexpr const char* names[]{"idle", "left", "right", "shake", "unknown"};
    return names[static_cast<unsigned>(label)];
}

Prediction predict(const Sample* window, int32_t* logits) {
    int32_t means[3]{};
    for (int t = 0; t < samples; ++t) {
        for (int a = 0; a < 3; ++a) means[a] += window[t].values[a];
    }
    for (auto& mean : means) mean /= samples;
    int8_t input[samples][axes];
    for (int t = 0; t < samples; ++t) {
        for (int a = 0; a < axes; ++a) {
            input[t][a] = static_cast<int8_t>(raw_to_input(window[t].values[a] - (a < 3 ? means[a] : 0)));
        }
    }

    constexpr int channels = model::channels;
    constexpr int conv_steps = (samples - model::kernel) / 2 + 1;
    constexpr int steps_per_bin = conv_steps / model::bins;
    static_assert(conv_steps % model::bins == 0);
    int32_t pooled[model::bins][channels]{};
    for (int t = 0; t < conv_steps; ++t) {
        for (int c = 0; c < channels; ++c) {
            int32_t acc = model::conv_bias[c];
            for (int k = 0; k < model::kernel; ++k) {
                for (int a = 0; a < axes; ++a) {
                    acc += input[t * 2 + k][a] * model::conv_weights[(k * axes + a) * channels + c];
                }
            }
            pooled[t / steps_per_bin][c] += relu_requant(acc);
        }
    }

    int best = -1;
    int32_t top = INT32_MIN;
    int32_t runner_up = INT32_MIN;
    for (int i = 0; i < classes; ++i) {
        int32_t score = model::dense_bias[i];
        for (int bin = 0; bin < model::bins; ++bin) {
            for (int c = 0; c < channels; ++c) {
                const auto average = (pooled[bin][c] + steps_per_bin / 2) / steps_per_bin;
                score += average * model::dense_weights[(bin * channels + c) * classes + i];
            }
        }
        if (logits) logits[i] = score;
        if (score > top) {
            runner_up = top;
            top = score;
            best = i;
        } else if (score > runner_up) {
            runner_up = score;
        }
    }
    const int32_t margin = top - runner_up;
    return {margin >= model::margin_threshold ? static_cast<Label>(best) : Label::Unknown, margin};
}

bool Stream::push(uint32_t sequence, const Sample& sample, Prediction& output) {
    if (size_ && sequence != last_sequence_ + 1u) {
        next_ = 0;
        size_ = 0;
        until_inference_ = samples;
    }
    last_sequence_ = sequence;
    ring_[next_] = sample;
    next_ = (next_ + 1) % samples;
    if (size_ < samples) ++size_;
    if (--until_inference_ != 0) return false;

    Sample ordered[samples];
    for (int t = 0; t < samples; ++t) ordered[t] = ring_[(next_ + t) % samples];
    output = predict(ordered);
    until_inference_ = hop;
    return true;
}
}
