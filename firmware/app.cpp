#include "board.hpp"
#include "queue.h"

namespace {
struct Packet { uint32_t sequence; motion::Sample sample; };
QueueHandle_t samples;

void capture_task(void*) {
    board::start(xTaskGetCurrentTaskHandle());
    uint32_t sequence = 0;
    for (;;) {
        board::enable_data_ready(false);
        if (!board::probe()) {
            ++sequence;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        motion::Sample discard{};
        (void)board::read(discard);  // Release any data-ready level set during configuration.
        board::enable_data_ready(true);
        TickType_t last_ready = xTaskGetTickCount();
        for (;;) {
            const uint32_t count = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(40));
            sequence += count ? count : 1u;
            if (!count) break;  // Re-probe and clear a stuck data-ready level.
            const TickType_t now = xTaskGetTickCount();
            // DRDY can stay asserted until read. An elapsed period can expose
            // a gap even when the notification count contains only one edge.
            if (count == 1u && now - last_ready > pdMS_TO_TICKS(15)) ++sequence;
            last_ready = now;
            Packet packet{sequence, {}};
            if (!board::read(packet.sample)) break;
            // Skip the newest sample when the queue is full. Its sequence is
            // still consumed, so the consumer restarts the window at the gap.
            (void)xQueueSend(samples, &packet, 0);
        }
    }
}

void infer_task(void*) {
    motion::Stream stream;
    Packet packet{};
    motion::Label reported = motion::Label::Unknown;
    motion::Label previous = motion::Label::Unknown;
    unsigned repeats = 0;
    uint32_t last = 0;
    bool first = true;
    board::text("motion,104Hz,ax,ay,az,gx,gy,gz\r\n");
    for (;;) {
        if (xQueueReceive(samples, &packet, pdMS_TO_TICKS(600)) != pdTRUE) {
            board::led(false);
            board::text("status,no_samples\r\n");
            continue;
        }
        if (!first && packet.sequence != last + 1u) {
            previous = reported = motion::Label::Unknown;
            repeats = 0;
            board::led(false);
        }
        first = false;
        last = packet.sequence;
#ifdef MOTION_CAPTURE
        board::text("sample,");
        board::number(static_cast<int32_t>(packet.sequence));
        for (int16_t value : packet.sample.values) {
            board::text(",");
            board::number(value);
        }
        board::text("\r\n");
#endif
        motion::Prediction prediction{};
        if (!stream.push(packet.sequence, packet.sample, prediction)) continue;
        repeats = prediction.label == previous ? (repeats < 2 ? repeats + 1 : 2) : 1;
        previous = prediction.label;
        if (repeats < 2 || previous == reported) continue;
        reported = previous;
        board::led(reported != motion::Label::Unknown && reported != motion::Label::Idle);
        board::text("gesture,");
        board::text(motion::name(reported));
        board::text(",");
        board::number(prediction.margin);
        board::text("\r\n");
    }
}
}

extern "C" void appFault() {
    __asm volatile("cpsid i");
    for (;;) { __asm volatile("wfi"); }
}

extern "C" void appMain() {
    board::setup();
    samples = xQueueCreate(32, sizeof(Packet));
    configASSERT(samples != nullptr);
    configASSERT(xTaskCreate(capture_task, "imu", 320, nullptr, 3, nullptr) == pdPASS);
    configASSERT(xTaskCreate(infer_task, "motion", 768, nullptr, 2, nullptr) == pdPASS);
    vTaskStartScheduler();
    appFault();
}
