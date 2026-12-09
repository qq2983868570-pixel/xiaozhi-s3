#ifndef WEATHER_CLIENT_H_
#define WEATHER_CLIENT_H_

#include <string>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// 天气客户端：周期从 Open-Meteo（免 Key）拉取当前温度与天气码，
// 线程安全缓存成短文本（如 "24° 多云"）供显示层读取。
class WeatherClient {
public:
    static WeatherClient& Instance();

    // 启动周期任务（幂等，重复调用安全）
    void Start();

    // 返回缓存文本；尚未拿到数据时返回空串
    std::string GetText() const;

private:
    WeatherClient();
    WeatherClient(const WeatherClient&) = delete;
    WeatherClient& operator=(const WeatherClient&) = delete;

    void TaskLoop();
    bool Fetch();
    static void TaskEntry(void* arg);
    void SetText(const std::string& text);

    SemaphoreHandle_t mutex_;
    std::string text_;
    bool started_ = false;
};

#endif // WEATHER_CLIENT_H_

// weather_client.h v1.0 2026-12-08
