#include "LogManager.hpp"

#ifdef CONFIG_DEBUG_LOG_ENABLE

#include <algorithm>
#include <cstdio>
#include <cstring>
#include "esp_spiffs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* TAG = "[LogManager]";

LogManager logManager;

// ---------- SPIFFS helpers ----------

void LogManager::mountSpiffs()
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/logs",
        .partition_label = "spiffs",
        .max_files = CONFIG_DEBUG_LOG_PERSISTENT_BOOTS + 1,
        .format_if_mount_failed = true,
    };

    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    if (ret == ESP_OK)
    {
        spiffs_mounted_ = true;
        ESP_LOGI(TAG, "SPIFFS mounted for persistent logs");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to mount SPIFFS: %s", esp_err_to_name(ret));
    }
}

void LogManager::rotateLogs()
{
    if (!spiffs_mounted_)
        return;

    const int max_boots = CONFIG_DEBUG_LOG_PERSISTENT_BOOTS;

    // Delete the oldest file
    char path[32];
    snprintf(path, sizeof(path), "/logs/log_%d.txt", max_boots - 1);
    remove(path);

    // Shift remaining files: log_N-2 -> log_N-1, ... , log_0 -> log_1
    for (int i = max_boots - 2; i >= 0; i--)
    {
        char src[32];
        char dst[32];
        snprintf(src, sizeof(src), "/logs/log_%d.txt", i);
        snprintf(dst, sizeof(dst), "/logs/log_%d.txt", i + 1);
        rename(src, dst);
    }

    // Create empty current log file
    FILE* f = fopen("/logs/log_0.txt", "w");
    if (f)
    {
        fclose(f);
    }
}

// ---------- RAM ringbuffer ----------

static const char* levelToStr(esp_log_level_t level)
{
    switch (level)
    {
    case ESP_LOG_ERROR:
        return "E";
    case ESP_LOG_WARN:
        return "W";
    default:
        return "?";
    }
}

static esp_log_level_t detectLevel(const char* msg)
{
    // ESP_LOG format: "\033[0;3Xm<tag>" or "E (<timestamp>)" / "W (<timestamp>)"
    if (!msg)
        return ESP_LOG_NONE;

    // Check for ANSI color codes used by ESP_LOG
    const char* p = msg;
    // Skip leading ANSI escape if present
    if (p[0] == '\033' && p[1] == '[')
    {
        // \033[0;31m = RED = ERROR, \033[0;33m = YELLOW = WARN
        if (strstr(p, "\033[0;31m"))
            return ESP_LOG_ERROR;
        if (strstr(p, "\033[0;33m"))
            return ESP_LOG_WARN;
    }

    // Plain text fallback: "E (12345) tag: ..."
    if (p[0] == 'E' && p[1] == ' ')
        return ESP_LOG_ERROR;
    if (p[0] == 'W' && p[1] == ' ')
        return ESP_LOG_WARN;

    return ESP_LOG_NONE;
}

int LogManager::logHook(const char* format, va_list args)
{
    // Always forward to original output first
    va_list args_copy;
    va_copy(args_copy, args);
    int ret = logManager.original_vprintf_(format, args_copy);
    va_end(args_copy);

    if (!logManager.enabled_.load())
        return ret;

    // ESP_LOGx puts the level in front of the format itself. A line that is not kept ends
    // here, before anything is formatted: it must not cost the calling task stack.
    const bool has_level_prefix = format && (format[0] == '\033' || (format[0] != '\0' && format[1] == ' '));
    if (has_level_prefix && detectLevel(format) == ESP_LOG_NONE)
        return ret;

    logManager.capture(format, args);
    return ret;
}

// Not part of logHook(), so that the buffer is on the stack only for lines that are stored.
__attribute__((noinline)) void LogManager::capture(const char* format, va_list args)
{
    LogEntry entry{};
    vsnprintf(entry.message, sizeof(entry.message), format, args);

    entry.level = detectLevel(entry.message);
    if (entry.level != ESP_LOG_ERROR && entry.level != ESP_LOG_WARN)
        return;
    entry.timestamp_ms = esp_timer_get_time() / 1000;

    // Store the message without ANSI escape codes for cleaner output
    char* text = entry.message;
    if (text[0] == '\033')
    {
        // Skip past the escape sequence: \033[X;XXm
        const char* m = strchr(text, 'm');
        if (m)
            memmove(text, m + 1, strlen(m + 1) + 1);
    }
    // Also trim trailing reset sequence \033[0m
    char* reset = strstr(text, "\033[0m");
    if (reset)
        *reset = '\0';
    // Trim trailing newline
    size_t len = strlen(text);
    while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r'))
        text[--len] = '\0';

    // Write to RAM ringbuffer
    {
        std::lock_guard<std::mutex> lock(ring_mutex_);
        ring_[ring_head_] = entry;
        ring_head_ = (ring_head_ + 1) % CONFIG_DEBUG_LOG_RINGBUFFER_SIZE;
        if (ring_count_ < CONFIG_DEBUG_LOG_RINGBUFFER_SIZE)
            ring_count_++;
    }

    // Queue for persistent storage
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        pending_.push_back(entry);
    }
}

// ---------- Persistent flush ----------

void LogManager::flushPendingLogs()
{
    if (!spiffs_mounted_)
        return;

    std::vector<LogEntry> to_write;
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        if (pending_.empty())
            return;
        to_write.swap(pending_);
    }

    FILE* f = fopen("/logs/log_0.txt", "a");
    if (!f)
        return;

    for (const auto& e : to_write)
    {
        fprintf(f, "[%lld] %s %s\n", (long long)e.timestamp_ms, levelToStr(e.level), e.message);
    }
    fclose(f);
}

void LogManager::flushTaskEntry(void* arg)
{
    static_cast<LogManager*>(arg)->flushLoop();
}

void LogManager::flushLoop()
{
    const TickType_t interval = pdMS_TO_TICKS(CONFIG_DEBUG_LOG_FLUSH_INTERVAL_MS);
    while (true)
    {
        vTaskDelay(interval);
        flushPendingLogs();
    }
}

// ---------- Public API ----------

void LogManager::setEnabled(const bool enabled)
{
    enabled_.store(enabled);
    if (!enabled)
    {
        flushPendingLogs();
    }
}

bool LogManager::isEnabled() const
{
    return enabled_.load();
}

void LogManager::setup()
{
    mountSpiffs();
    rotateLogs();
    ESP_LOGI(TAG, "Log capture enabled, ringbuffer=%d entries, persistent boots=%d",
             CONFIG_DEBUG_LOG_RINGBUFFER_SIZE, CONFIG_DEBUG_LOG_PERSISTENT_BOOTS);
}

void LogManager::start()
{
    // Hook into esp_log output
    original_vprintf_ = esp_log_set_vprintf(&LogManager::logHook);

    // A flash write that has to make room first (SPIFFS garbage collection) took 3144 bytes.
    xTaskCreate(&LogManager::flushTaskEntry, "LogFlush", 1024 * 6, this, 1, nullptr);
    ESP_LOGI(TAG, "Log capture started, enabled=%s, flush interval=%d ms", isEnabled() ? "true" : "false", CONFIG_DEBUG_LOG_FLUSH_INTERVAL_MS);
}

std::vector<LogEntry> LogManager::getRecentLogs() const
{
    std::lock_guard<std::mutex> lock(ring_mutex_);
    std::vector<LogEntry> result;
    result.reserve(ring_count_);

    if (ring_count_ == 0)
        return result;

    // Return oldest-first
    size_t start = (ring_count_ < CONFIG_DEBUG_LOG_RINGBUFFER_SIZE) ? 0 : ring_head_;
    for (size_t i = 0; i < ring_count_; i++)
    {
        size_t idx = (start + i) % CONFIG_DEBUG_LOG_RINGBUFFER_SIZE;
        result.push_back(ring_[idx]);
    }
    return result;
}

std::string LogManager::getPersistentLogs() const
{
    if (!spiffs_mounted_)
        return "SPIFFS not mounted";

    // Flush any pending entries before reading
    const_cast<LogManager*>(this)->flushPendingLogs();

    std::string result;
    const int max_boots = CONFIG_DEBUG_LOG_PERSISTENT_BOOTS;

    // Read from oldest to newest
    for (int i = max_boots - 1; i >= 0; i--)
    {
        char path[32];
        snprintf(path, sizeof(path), "/logs/log_%d.txt", i);

        FILE* f = fopen(path, "r");
        if (!f)
            continue;

        result += "--- boot -";
        result += std::to_string(i);
        result += " ---\n";

        char line[256];
        while (fgets(line, sizeof(line), f))
        {
            result += line;
        }
        fclose(f);
    }

    if (result.empty())
        result = "No persistent logs available";

    return result;
}

bool LogManager::clearPersistentLogs()
{
    if (!spiffs_mounted_)
        return false;

    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        pending_.clear();
    }

    const int max_boots = CONFIG_DEBUG_LOG_PERSISTENT_BOOTS;
    bool success = true;
    for (int i = 0; i < max_boots; i++)
    {
        char path[32];
        snprintf(path, sizeof(path), "/logs/log_%d.txt", i);
        if (remove(path) != 0)
        {
            FILE* f = fopen(path, "r");
            if (f)
            {
                fclose(f);
                success = false;
            }
        }
    }

    FILE* f = fopen("/logs/log_0.txt", "w");
    if (!f)
        return false;

    fclose(f);
    return success;
}

#endif  // CONFIG_DEBUG_LOG_ENABLE
