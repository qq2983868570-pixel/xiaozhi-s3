#include "weather_client.h"

#include <cstdio>
#include <cstring>
#include <esp_log.h>
#include <freertos/task.h>
#include <cJSON.h>

#include "board.h"
#include "config.h"

#define TAG "weather"

namespace {

// WMO weather_code → 界面短词（归并到常见天气）
const char* WeatherDesc(int code) {
    switch (code) {
        case 0:  return "晴";
        case 1:  return "晴";
        case 2:  return "多云";
        case 3:  return "阴";
        case 45:
        case 48: return "雾";
        case 51:
        case 53:
        case 55:
        case 56:
        case 57: return "毛毛雨";
        case 61:
        case 63:
        case 65: return "雨";
        case 66:
        case 67: return "冻雨";
        case 71:
        case 73:
        case 75:
        case 77: return "雪";
        case 80:
        case 81:
        case 82: return "阵雨";
        case 85:
        case 86: return "阵雪";
        case 95:
        case 96:
        case 99: return "雷雨";
        default: return "阴";
    }
}

}  // namespace

WeatherClient& WeatherClient::Instance() {
    static WeatherClient instance;
    return instance;
}

WeatherClient::WeatherClient() {
    mutex_ = xSemaphoreCreateMutex();
}

void WeatherClient::Start() {
    if (started_) {
        return;
    }
    started_ = true;
    BaseType_t ok = xTaskCreate(TaskEntry, "weather", 9216, this, 3, nullptr);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create weather task");
        started_ = false;
    }
}

void WeatherClient::TaskEntry(void* arg) {
    static_cast<WeatherClient*>(arg)->TaskLoop();
}

void WeatherClient::TaskLoop() {
    // 首次联网前持续重试；成功后按常规周期刷新，失败用短间隔重试。
    bool last_ok = false;
    while (true) {
        bool ok = Fetch();
        TickType_t delay_ticks = ok ? (WEATHER_REFRESH_SEC * 1000 / portTICK_PERIOD_MS)
                                    : (30 * 1000 / portTICK_PERIOD_MS);
        if (ok && !last_ok) {
            ESP_LOGI(TAG, "Weather updated: %s", GetText().c_str());
        }
        last_ok = ok;
        vTaskDelay(delay_ticks);
    }
}

bool WeatherClient::Fetch() {
    auto& board = Board::GetInstance();
    auto net = board.GetNetwork();
    if (net == nullptr) {
        return false;
    }

    auto http = net->CreateHttp(0);
    if (http == nullptr) {
        return false;
    }
    http->SetTimeout(8000);

    char url[192];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
             "&current=temperature_2m,weather_code&timezone=Asia/Shanghai",
             (double)WEATHER_LAT, (double)WEATHER_LON);

    if (auto opened = http->Open("GET", url); !opened) {
        ESP_LOGW(TAG, "Open failed: %s", opened.error().ToString().c_str());
        http->Close();
        return false;
    }

    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        ESP_LOGW(TAG, "Bad status: %s", status ? std::to_string(*status).c_str() : "n/a");
        http->Close();
        return false;
    }

    std::string body = http->ReadAll();
    http->Close();

    cJSON* root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        ESP_LOGW(TAG, "JSON parse failed (%d bytes)", (int)body.size());
        return false;
    }

    double temp = 0.0;
    int code = -1;
    cJSON* current = cJSON_GetObjectItem(root, "current");
    if (current != nullptr) {
        cJSON* t = cJSON_GetObjectItem(current, "temperature_2m");
        cJSON* w = cJSON_GetObjectItem(current, "weather_code");
        if (t != nullptr && cJSON_IsNumber(t)) {
            temp = t->valuedouble;
        }
        if (w != nullptr && cJSON_IsNumber(w)) {
            code = w->valueint;
        }
    }
    cJSON_Delete(root);

    if (code < 0) {
        return false;
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "%.0f° %s", temp, WeatherDesc(code));
    SetText(buf);
    return true;
}

void WeatherClient::SetText(const std::string& text) {
    if (mutex_ != nullptr) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
    }
    text_ = text;
    if (mutex_ != nullptr) {
        xSemaphoreGive(mutex_);
    }
}

std::string WeatherClient::GetText() const {
    if (mutex_ != nullptr) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
    }
    std::string copy = text_;
    if (mutex_ != nullptr) {
        xSemaphoreGive(mutex_);
    }
    return copy;
}

// weather_client.cc v1.0 2026-12-08
