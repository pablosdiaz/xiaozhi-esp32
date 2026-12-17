#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <functional>

// Runs `work` in its own task and waits for it to finish. A TLS handshake needs more stack than
// the main task, where the MCP tools run, can spare. Returns false if the task could not start.
inline bool RunInWorkerTask(const char* name, std::function<void()> work) {
    struct Context {
        std::function<void()> work;
        SemaphoreHandle_t done;
    } context{std::move(work), xSemaphoreCreateBinary()};
    if (context.done == nullptr) {
        return false;
    }
    const bool created = xTaskCreate(
                             [](void* arg) {
                                 auto context = static_cast<Context*>(arg);
                                 context->work();
                                 xSemaphoreGive(context->done);
                                 vTaskDelete(nullptr);
                             },
                             name, 8192, &context, 3, nullptr) == pdPASS;
    if (created) {
        xSemaphoreTake(context.done, portMAX_DELAY);
    }
    vSemaphoreDelete(context.done);
    return created;
}
