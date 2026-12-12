#include "board.hpp"
#include "semphr.h"

namespace {
volatile uint32_t& reg(uint32_t address) { return *reinterpret_cast<volatile uint32_t*>(address); }
constexpr uint32_t rcc = 0x40023800, a = 0x40020000, b = 0x40020400;
constexpr uint32_t i2c = 0x40005400, uart = 0x40004400, syscfg = 0x40013800;
constexpr uint32_t exti = 0x40013C00, dma = 0x40026000, stream = dma + 0x10;
constexpr uint32_t cr1 = i2c, cr2 = i2c + 4, data = i2c + 0x10, sr1 = i2c + 0x14, sr2 = i2c + 0x18;
constexpr uint32_t ack = 1u << 10, stop = 1u << 9, last = 1u << 12, dma_on = 1u << 11;
constexpr uint32_t dma_tc = 1u << 5, dma_errors = (1u << 3) | (1u << 2) | 1u;
constexpr uint32_t dma_flags = dma_tc | dma_errors | (1u << 4);
constexpr uint32_t drdy = 1u << 5, cycle = 0xE0001004;
constexpr unsigned dma_irq = 11, exti_irq = 23, irq_priority = 6;
constexpr unsigned sensor_bytes = 12;
static_assert(irq_priority >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY);
alignas(4) volatile uint8_t rx[sensor_bytes];
SemaphoreHandle_t dma_done;
TaskHandle_t reader;
uint8_t sensor_address;
volatile bool transfer_ok;

bool wait_flag(uint32_t address, uint32_t mask, bool set) {
    const uint32_t begin = reg(cycle);
    do {
        if (address == sr1 && (reg(sr1) & 0x0F00u)) return false;
        if (((reg(address) & mask) != 0) == set) return true;
    } while (reg(cycle) - begin < configCPU_CLOCK_HZ / 1000 * 3);
    return false;
}

void irq_enable(unsigned irq) {
    auto* priority = reinterpret_cast<volatile uint8_t*>(0xE000E400u);
    priority[irq] = irq_priority << (8 - configPRIO_BITS);
    reg(0xE000E280u) = 1u << irq;
    reg(0xE000E100u) = 1u << irq;
}

void i2c_setup() {
    reg(rcc + 0x20) |= 1u << 21;
    reg(rcc + 0x20) &= ~(1u << 21);
    reg(cr2) = 16;                // APB1 = HSI at 16 MHz
    reg(i2c + 8) = 1u << 14;     // Reserved OAR1 bit required by RM0368
    reg(i2c + 0x1c) = 80;        // Standard mode, 100 kHz
    reg(i2c + 0x20) = 17;
    reg(cr1) = 1;
}

void reset_bus() {
    taskENTER_CRITICAL();
    reg(cr2) &= ~(dma_on | last);
    reg(stream) &= ~1u;
    const bool disabled = wait_flag(stream, 1u, false);
    reg(dma + 8) = dma_flags;
    reg(0xE000E280u) = 1u << dma_irq;
    i2c_setup();
    taskEXIT_CRITICAL();
    if (!disabled) appFault();
}

void clear_addr() {
    (void)reg(sr1);
    (void)reg(sr2);
}

bool address(uint8_t target, bool receive) {
    reg(cr1) |= 1u << 8;
    if (!wait_flag(sr1, 1u, true)) return false;
    reg(data) = (target << 1) | static_cast<unsigned>(receive);
    return wait_flag(sr1, 1u << 1, true);
}

bool select_register(uint8_t target, uint8_t addr) {
    if (!wait_flag(sr2, 1u << 1, false) || !address(target, false)) return false;
    clear_addr();
    if (!wait_flag(sr1, 1u << 7, true)) return false;
    reg(data) = addr;
    return wait_flag(sr1, 1u << 2, true);
}

bool read_one(uint8_t target, uint8_t addr, uint8_t& value) {
    if (!select_register(target, addr) || !address(target, true)) {
        reset_bus();
        return false;
    }
    taskENTER_CRITICAL();
    reg(cr1) &= ~ack;
    clear_addr();
    reg(cr1) |= stop;
    taskEXIT_CRITICAL();
    if (!wait_flag(sr1, 1u << 6, true)) {
        reset_bus();
        return false;
    }
    value = static_cast<uint8_t>(reg(data));
    return true;
}

bool write_one(uint8_t addr, uint8_t value) {
    if (select_register(sensor_address, addr)) {
        reg(data) = value;
        if (wait_flag(sr1, 1u << 2, true)) {
            reg(cr1) |= stop;
            return true;
        }
    }
    reset_bus();
    return false;
}

int16_t word(unsigned offset) {
    return static_cast<int16_t>(static_cast<uint16_t>(rx[offset]) |
                                static_cast<uint16_t>(rx[offset + 1]) << 8);
}
}

namespace board {
void setup() {
    reg(0xE000EDFC) |= 1u << 24; // DWT cycle counter
    reg(cycle) = 0;
    reg(0xE0001000) |= 1;
    reg(rcc + 0x30) |= 3u | (1u << 21);   // GPIO A/B and DMA1
    reg(rcc + 0x40) |= (1u << 21) | (1u << 17);
    reg(rcc + 0x44) |= 1u << 14;          // SYSCFG
    (void)reg(rcc + 0x44);

    reg(a) = (reg(a) & ~((3u << 4) | (3u << 10))) | (2u << 4) | (1u << 10);
    reg(a + 0x20) = (reg(a + 0x20) & ~(15u << 8)) | (7u << 8);
    reg(uart + 8) = (configCPU_CLOCK_HZ + 57600) / 115200;
    reg(uart + 0x0c) = (1u << 13) | (1u << 3);

    reg(b) = (reg(b) & ~((3u << 10) | (15u << 16))) | (10u << 16);
    reg(b + 4) |= (3u << 8);              // PB8/PB9 open drain
    reg(b + 8) |= (15u << 16);
    reg(b + 0x24) = (reg(b + 0x24) & ~255u) | 0x44;
    reg(syscfg + 0x0c) = (reg(syscfg + 0x0c) & ~(15u << 4)) | (1u << 4);
    reg(exti + 8) |= drdy;
    reg(exti + 0x0c) &= ~drdy;
    i2c_setup();
    dma_done = xSemaphoreCreateBinary();
    configASSERT(dma_done != nullptr);
}

void start(TaskHandle_t sensor_task) {
    reader = sensor_task;
    irq_enable(dma_irq);
    irq_enable(exti_irq);
}

void enable_data_ready(bool enable) {
    reg(exti) &= ~drdy;
    reg(exti + 0x14) = drdy;
    (void)ulTaskNotifyTake(pdTRUE, 0);
    if (enable) reg(exti) |= drdy;
}

bool probe() {
    uint8_t id = 0;
    sensor_address = 0x6a;
    if (!read_one(sensor_address, 0x0f, id) || id != 0x6a) {
        sensor_address = 0x6b;
        if (!read_one(sensor_address, 0x0f, id) || id != 0x6a) return false;
    }
    return write_one(0x12, 0x44) &&   // BDU, IF_INC
           write_one(0x10, 0x40) &&   // Accelerometer 104 Hz, +/-2 g
           write_one(0x11, 0x40) &&   // Gyroscope 104 Hz, +/-250 dps
           write_one(0x0d, 0x02);     // Gyroscope data ready on INT1
}

bool read(motion::Sample& sample) {
    if (!select_register(sensor_address, 0x22)) {
        reset_bus();
        return false;
    }
    reg(cr1) |= ack;
    if (!address(sensor_address, true)) {
        reset_bus();
        return false;
    }
    (void)xSemaphoreTake(dma_done, 0);
    transfer_ok = false;
    reg(dma + 8) = dma_flags;
    reg(stream + 4) = sensor_bytes;
    reg(stream + 8) = data;
    reg(stream + 0x0c) = reinterpret_cast<uintptr_t>(rx);
    reg(stream + 0x14) = 1u << 7;
    reg(stream) = (1u << 25) | (1u << 10) | (1u << 4) | (1u << 2) | (1u << 1) | 1u;
    reg(cr2) |= last | dma_on;
    clear_addr();

    if (xSemaphoreTake(dma_done, pdMS_TO_TICKS(6)) != pdTRUE || !transfer_ok ||
        !wait_flag(sr2, 1u << 1, false)) {
        reset_bus();
        return false;
    }
    __asm volatile("dmb" ::: "memory");
    for (unsigned axis = 0; axis < 3; ++axis) {
        sample.values[axis] = word(6 + axis * 2);
        sample.values[axis + 3] = word(axis * 2);
    }
    return true;
}

void text(const char* value) {
    while (*value) {
        while ((reg(uart) & (1u << 7)) == 0) {}
        reg(uart + 4) = static_cast<uint8_t>(*value++);
    }
}

void number(int32_t value) {
    uint32_t digits = static_cast<uint32_t>(value);
    if (value < 0) {
        text("-");
        digits = 0u - digits;
    }
    char temp[11]{};
    int position = 10;
    do {
        temp[--position] = static_cast<char>('0' + digits % 10);
        digits /= 10;
    } while (digits);
    text(temp + position);
}

void led(bool active) { reg(a + 0x18) = 1u << (active ? 5 : 21); }
}

extern "C" void DMA1_Stream0_IRQHandler() {
    const uint32_t flags = reg(dma) & dma_flags;
    reg(dma + 8) = flags;
    if (!(flags & (dma_tc | dma_errors))) return;
    reg(cr1) |= stop;
    reg(cr2) &= ~(last | dma_on);
    transfer_ok = (flags & dma_tc) && !(flags & dma_errors);
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(dma_done, &wake);
    portYIELD_FROM_ISR(wake);
}

extern "C" void EXTI9_5_IRQHandler() {
    reg(exti + 0x14) = drdy;
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(reader, &wake);
    portYIELD_FROM_ISR(wake);
}
