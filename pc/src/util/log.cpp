#include "util/log.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <mutex>

namespace karaoke::util {

namespace {

std::mutex g_mutex;
std::ofstream g_file;
std::function<void(const std::string&)> g_sink;

std::string timestamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond,
                  t.wMilliseconds);
    return buf;
}

}  // namespace

void log(const std::string& message) {
    const std::string line = timestamp() + " " + message;
    std::lock_guard lock(g_mutex);
    OutputDebugStringA((line + "\n").c_str());
    if (g_file.is_open()) {
        g_file << line << '\n';
        g_file.flush();
    }
    if (g_sink)
        g_sink(line);
}

void setLogFile(const std::wstring& path) {
    std::lock_guard lock(g_mutex);
    if (g_file.is_open())
        g_file.close();
    if (!path.empty())
        g_file.open(path, std::ios::app | std::ios::binary);
}

void setLogSink(std::function<void(const std::string&)> sink) {
    std::lock_guard lock(g_mutex);
    g_sink = std::move(sink);
}

std::string toUtf8(const std::wstring& s) {
    if (s.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0,
                                      nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L' ');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

}  // namespace karaoke::util
