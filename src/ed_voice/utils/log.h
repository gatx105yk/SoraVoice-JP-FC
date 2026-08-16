#ifndef __UTILS_LOG_H__
#define __UTILS_LOG_H__

#ifndef LOG
#ifdef LOG_NOLOG
#define LOG(...)
#else
#include <chrono>
#include <ctime>
#include <cstdio>
#include <mutex>

// One line must reach the file as ONE atomic unit. The old macro emitted the timestamp, the body and
// the newline as three separate fprintf calls with no lock, so lines from the game thread and the
// BGM-monitor thread interleaved ("[ts][ts]msgAmsgB") and the log became unreadable exactly when it
// mattered most. Serialize the whole line, and use the thread-safe localtime_s (plain localtime
// returns a shared static tm that another thread can overwrite mid-format).
inline std::mutex& _log_mutex() { static std::mutex m; return m; }

#ifndef LOG_FILENAME
#define LOG_FILENAME "voice/ed_voice.log"
#endif

#ifndef LOG_NOFILEOUT
// Keep the log file open for the whole session instead of fopen/fclose per line.
// The per-call open+close was heavy enough on XP (from the audio worker / game thread)
// to disturb playback; a persistent handle + fflush is far lighter.
inline std::FILE* _log_file_handle() {
    static std::FILE* _lf = std::fopen(LOG_FILENAME, "a");
    return _lf;
}
#define LOG_TO_FILE(format, ...) \
        if (std::FILE* _f = _log_file_handle()) {\
            std::fprintf(_f, "[%04d-%02d-%02d %02d:%02d:%02d.%03d]",\
                             _t->tm_year + 1900, _t->tm_mon + 1, _t->tm_mday,\
                             _t->tm_hour, _t->tm_min, _t->tm_sec, (int)_millis_part);\
            std::fprintf(_f, format, ##__VA_ARGS__);\
            std::fprintf(_f, "\n");\
            std::fflush(_f);\
        }
#else
#define LOG_TO_FILE(...)
#endif

#ifndef LOG_NOSTDOUT
#define LOG_TO_STDOUT(format, ...) \
        std::printf("[%04d-%02d-%02d %02d:%02d:%02d.%03d]",\
                    _t->tm_year + 1900, _t->tm_mon + 1, _t->tm_mday,\
                    _t->tm_hour, _t->tm_min, _t->tm_sec, (int)_millis_part);\
        std::printf(format, ##__VA_ARGS__);\
        std::printf("\n");\
        std::fflush(stdout);
#else
#define LOG_TO_STDOUT(...)
#endif

#define LOG(format, ...)  {\
        using std::chrono::system_clock;\
        auto _now = system_clock::now();\
        auto _millis_part = std::chrono::duration_cast<std::chrono::milliseconds>(\
                _now.time_since_epoch()).count() % 1000;\
        auto _tt = system_clock::to_time_t(_now);\
        std::tm _tmbuf{};\
        localtime_s(&_tmbuf, &_tt);\
        const std::tm* _t = &_tmbuf;\
        std::scoped_lock<std::mutex> _log_lk(_log_mutex());\
        LOG_TO_FILE(format, ##__VA_ARGS__);\
        LOG_TO_STDOUT(format, ##__VA_ARGS__);\
    }

#endif  // !LOG_NOLOG
#endif  //!LOG

#endif  // __UTILS_LOG_H__
