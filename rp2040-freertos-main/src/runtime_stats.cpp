extern "C" {
#include "hardware/timer.h"
#include "pico/stdlib.h"

// Simple example: use a free-running counter
uint32_t read_runtime_ctr(void) {
    return time_us_32(); // returns microseconds from boot
}
}
