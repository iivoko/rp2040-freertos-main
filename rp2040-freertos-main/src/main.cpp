#include "pico/stdlib.h"
#include <cstdio>
#include <cstdint>

extern "C" {
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
}

// --- Configuration ---
constexpr uint LED_PIN = 22;                  // LED
constexpr uint BUTTON_PINS[3] = {9, 8, 7};    // SW0, SW1, SW2
constexpr UBaseType_t READER_PRIORITY = 1;
constexpr UBaseType_t PROCESS_PRIORITY = 2;
constexpr uint16_t QUEUE_LENGTH = 10;
constexpr TickType_t BUTTON_DEBOUNCE_MS = 20;
constexpr TickType_t BUTTON_POLL_MS = 10;
constexpr TickType_t OPEN_LOCK_MS = 5000;
constexpr TickType_t QUEUE_WAIT_MS = 5000;
constexpr uint16_t TASK_STACK_DEPTH = 512; // words

struct ReaderParams {
    uint gpio;
    QueueHandle_t queue;
    uint8_t id;
};

// --- Reader task ---
void reader_task(void* pvParameters) {
    auto *p = static_cast<ReaderParams*>(pvParameters);
    const uint gpio = p->gpio;
    const QueueHandle_t q = p->queue;
    const uint8_t id = p->id;

    gpio_init(gpio);
    gpio_set_dir(gpio, GPIO_IN);
    gpio_pull_up(gpio);

    int last_state = gpio_get(gpio);

    for (;;) {
        int state = gpio_get(gpio);
        if (state == 0 && last_state == 1) {
            sleep_ms(BUTTON_DEBOUNCE_MS);
            if (gpio_get(gpio) == 0) {
                printf("Reader %u (GPIO %u) detected press\n", id, gpio);
                xQueueSend(q, &id, 0);

                while (gpio_get(gpio) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(BUTTON_POLL_MS));
                }
            }
        }
        last_state = state;
        vTaskDelay(pdMS_TO_TICKS(BUTTON_POLL_MS));
    }
}

// --- Processing task ---
void processing_task(void* pvParameters) {
    enum State { START, W1, W2, W3, W4, OPEN };
    auto q = static_cast<QueueHandle_t>(pvParameters);

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    gpio_put(LED_PIN, 0);

    State state = START;
    uint8_t recv;

    for (;;) {
        if (xQueueReceive(q, &recv, pdMS_TO_TICKS(QUEUE_WAIT_MS)) == pdTRUE) {
            switch (state) {
                case START:
                    if (recv == 0) state = W1;
                    else state = START; // wrong button
                    break;
                case W1:
                    if (recv == 0) state = W2;
                    else state = START;
                    break;
                case W2:
                    if (recv == 2) state = W3;
                    else state = START;
                    break;
                case W3:
                    if (recv == 1) state = W4;
                    else state = START;
                    break;
                case W4:
                    if (recv == 2) {
                        printf("Sequence complete! Unlocking...\n");
                        gpio_put(LED_PIN, 1);
                        vTaskDelay(pdMS_TO_TICKS(OPEN_LOCK_MS));
                        gpio_put(LED_PIN, 0);
                        state = START;
                    } else {
                        state = START;
                    }
                    break;
            }
        } else {
            // timeout
            state = START;
        }
        printf("Current state = %d\n", state);
    }
}


// --- Main ---
int main() {
    stdio_init_all();

    auto buttonQueue = xQueueCreate(QUEUE_LENGTH, sizeof(uint8_t));
    if (!buttonQueue) while (true) tight_loop_contents();

    const char* taskNames[3] = {"SW0_reader", "SW1_reader", "SW2_reader"};
    static ReaderParams params[3];

    for (uint8_t i = 0; i < 3; ++i) {
        params[i] = {BUTTON_PINS[i], buttonQueue, i};
        if (xTaskCreate(reader_task, taskNames[i],
                        TASK_STACK_DEPTH, &params[i],
                        READER_PRIORITY, nullptr) != pdPASS) {
            while (true) tight_loop_contents();
        }
    }

    if (xTaskCreate(processing_task, "processor",
                    TASK_STACK_DEPTH, buttonQueue,
                    PROCESS_PRIORITY, nullptr) != pdPASS) {
        while (true) tight_loop_contents();
    }

    vTaskStartScheduler();
    while (true) tight_loop_contents();
}
