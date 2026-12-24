#pragma once

#include "Storage.h"
#include <atomic>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

enum class ExportState : uint32_t { Off, Starting, On, Stopping, Error };

class ExportServer {
public:
    void begin(CaptureLog& log);
    bool start();
    void stop();
    ExportState state() const { return state_.load(); }
    bool ownsStorage() const {
        const ExportState current = state();
        return current != ExportState::Off && current != ExportState::Error;
    }

private:
    static void worker(void* context);
    bool open();
    void close();
    static esp_err_t home(httpd_req_t* request);
    static esp_err_t download(httpd_req_t* request);
    static esp_err_t confirm(httpd_req_t* request);
    static esp_err_t erase(httpd_req_t* request);

    CaptureLog* log_ = nullptr;
    TaskHandle_t task_ = nullptr;
    httpd_handle_t http_ = nullptr;
    std::atomic<ExportState> state_{ExportState::Off};
    uint32_t confirmation_ = 0;
};
