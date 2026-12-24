#include "Export.h"
#include "Config.h"

#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>

namespace {
constexpr char PageStart[] =
    "<!doctype html><html lang='it'><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>LoRaScanPlus</title><body><main><h1>LoRaScanPlus</h1>";

void logApEvent(arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
        Serial.println("[WiFi] Client associato all'access point.");
        break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED: {
        const IPAddress address(info.wifi_ap_staipassigned.ip.addr);
        Serial.printf("[WiFi] DHCP ha assegnato %s.\n", address.toString().c_str());
        break;
    }
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
        Serial.println("[WiFi] Client disassociato.");
        break;
    default:
        break;
    }
}

esp_err_t sendPage(httpd_req_t* request, const char* content) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (httpd_resp_sendstr_chunk(request, PageStart) != ESP_OK ||
        httpd_resp_sendstr_chunk(request, content) != ESP_OK ||
        httpd_resp_sendstr_chunk(request, "</main></body></html>") != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(request, nullptr, 0);
}
}

void ExportServer::begin(CaptureLog& log) {
    log_ = &log;
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    WiFi.onEvent(logApEvent);
    if (xTaskCreate(worker, "export", 4096, this, 1, &task_) != pdPASS) task_ = nullptr;
}

bool ExportServer::start() {
    if (!task_) {
        state_ = ExportState::Error;
        return false;
    }
    ExportState current = state();
    if (current != ExportState::Off && current != ExportState::Error) return false;
    if (!state_.compare_exchange_strong(current, ExportState::Starting)) return false;
    xTaskNotifyGive(task_);
    return true;
}

void ExportServer::stop() {
    ExportState current = state();
    while (current == ExportState::Starting || current == ExportState::On) {
        if (state_.compare_exchange_weak(current, ExportState::Stopping)) {
            xTaskNotifyGive(task_);
            return;
        }
    }
}

void ExportServer::worker(void* context) {
    auto& self = *static_cast<ExportServer*>(context);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (self.state() == ExportState::Starting) {
            const bool opened = self.open();
            if (!opened) self.close();
            ExportState expected = ExportState::Starting;
            self.state_.compare_exchange_strong(
                expected, opened ? ExportState::On : ExportState::Error);
        }
        if (self.state() == ExportState::Stopping) {
            self.close();
            self.state_ = ExportState::Off;
        }
    }
}

bool ExportServer::open() {
    const IPAddress address(192, 168, 4, 1);
    const IPAddress mask(255, 255, 255, 0);
    const IPAddress firstLease(192, 168, 4, 2);
    if (!WiFi.mode(WIFI_AP)) {
        Serial.println("[WiFi] Avvio dell'interfaccia AP fallito.");
        return false;
    }

    wifi_config_t ap{};
    static_assert(sizeof(Config::ApSsid) <= sizeof(ap.ap.ssid), "SSID troppo lungo");
    static_assert(sizeof(Config::ApPassword) >= 9 && sizeof(Config::ApPassword) <= 64,
                  "WPA2 richiede una passphrase da 8 a 63 caratteri");
    memcpy(ap.ap.ssid, Config::ApSsid, sizeof(Config::ApSsid));
    memcpy(ap.ap.password, Config::ApPassword, sizeof(Config::ApPassword));
    ap.ap.ssid_len = sizeof(Config::ApSsid) - 1;
    ap.ap.channel = 1;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    ap.ap.max_connection = 4;
    ap.ap.beacon_interval = 100;
    const esp_err_t apError = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (apError != ESP_OK) {
        Serial.printf("[WiFi] Configurazione WPA2 fallita: %s (%d).\n",
                      esp_err_to_name(apError), int(apError));
        return false;
    }
    if (!WiFi.softAPConfig(address, address, mask, firstLease)) {
        Serial.println("[WiFi] Configurazione IP/DHCP fallita.");
        return false;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.lru_purge_enable = true;
    const esp_err_t httpError = httpd_start(&http_, &config);
    if (httpError != ESP_OK) {
        Serial.printf("[WiFi] Avvio server HTTP fallito: %s (%d).\n",
                      esp_err_to_name(httpError), int(httpError));
        return false;
    }

    const httpd_uri_t routes[] = {
        {"/", HTTP_GET, home, this},
        {"/acquisizioni.csv", HTTP_GET, download, this},
        {"/conferma", HTTP_GET, confirm, this},
        {"/cancella", HTTP_POST, erase, this},
    };
    for (const auto& route : routes) {
        if (httpd_register_uri_handler(http_, &route) != ESP_OK) return false;
    }
    Serial.printf("[WiFi] %s attiva, WPA2, canale %u, IP %s.\n", Config::ApSsid,
                  unsigned(ap.ap.channel), WiFi.softAPIP().toString().c_str());
    return true;
}

void ExportServer::close() {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    if (http_) {
        httpd_stop(http_);
        http_ = nullptr;
    }
    confirmation_ = 0;
}

esp_err_t ExportServer::home(httpd_req_t* request) {
    auto& self = *static_cast<ExportServer*>(request->user_ctx);
    const CaptureLog& log = *self.log_;
    const char* message = "";
    if (log.state() == StorageState::Full) message = "<p>Memoria piena.</p>";
    if (log.state() == StorageState::Error) message = "<p>Salvataggio sospeso: errore memoria.</p>";
    char body[480];
    snprintf(body, sizeof(body),
        "<p>Pacchetti salvati: %lu</p><p>Spazio occupato: %u / %u byte</p>%s"
        "<form action='/acquisizioni.csv'><button>Scarica CSV</button></form>"
        "<p><a href='/conferma'>Cancella acquisizioni</a></p>",
        static_cast<unsigned long>(log.savedPackets()), unsigned(log.usedBytes()),
        unsigned(log.totalBytes()), message);
    return sendPage(request, body);
}

esp_err_t ExportServer::download(httpd_req_t* request) {
    auto& self = *static_cast<ExportServer*>(request->user_ctx);
    const CaptureLog& log = *self.log_;
    size_t remaining = log.csvBytes();
    File file;
    if (remaining) {
        file = log.openCsv();
        if (!file) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "CSV non leggibile");
    }

    httpd_resp_set_type(request, "text/csv; charset=utf-8");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=acquisizioni.csv");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (!remaining) return httpd_resp_sendstr(request, CaptureLog::Header);

    char chunk[1024];
    while (remaining && self.state() == ExportState::On) {
        const size_t count = file.read(reinterpret_cast<uint8_t*>(chunk), min(remaining, sizeof(chunk)));
        if (!count || httpd_resp_send_chunk(request, chunk, count) != ESP_OK) return ESP_FAIL;
        remaining -= count;
    }
    return remaining ? ESP_FAIL : httpd_resp_send_chunk(request, nullptr, 0);
}

esp_err_t ExportServer::confirm(httpd_req_t* request) {
    auto& self = *static_cast<ExportServer*>(request->user_ctx);
    self.confirmation_ = esp_random() | 1U;
    char body[350];
    snprintf(body, sizeof(body),
        "<p>Vuoi eliminare tutte le acquisizioni salvate?</p>"
        "<form method='post' action='/cancella'>"
        "<input type='hidden' name='conferma' value='%08lX'>"
        "<button>Conferma cancellazione</button></form><p><a href='/'>Annulla</a></p>",
        static_cast<unsigned long>(self.confirmation_));
    return sendPage(request, body);
}

esp_err_t ExportServer::erase(httpd_req_t* request) {
    auto& self = *static_cast<ExportServer*>(request->user_ctx);
    char expected[24];
    const int length = snprintf(expected, sizeof(expected), "conferma=%08lX",
                               static_cast<unsigned long>(self.confirmation_));
    if (self.state() != ExportState::On || !self.confirmation_ ||
        request->content_len != size_t(length)) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Conferma necessaria");
    }
    char body[sizeof(expected)];
    int offset = 0;
    while (offset < length && self.state() == ExportState::On) {
        const int count = httpd_req_recv(request, body + offset, length - offset);
        if (count <= 0) return ESP_FAIL;
        offset += count;
    }
    if (self.state() != ExportState::On || offset != length ||
        memcmp(body, expected, length) != 0) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Conferma non valida");
    }
    self.confirmation_ = 0;
    if (!self.log_->erase()) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Cancellazione fallita");
    }
    httpd_resp_set_status(request, "303 See Other");
    httpd_resp_set_hdr(request, "Location", "/");
    return httpd_resp_send(request, nullptr, 0);
}
