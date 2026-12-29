#pragma once

#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

/* game modules */
#define CLIENT_DLL "client.dll"
#define ENGINE2_DLL "engine2.dll"
#define SCHEMASYSTEM_DLL "schemasystem.dll"

/* game signatures */
#define GET_SCHEMA_SYSTEM "48 89 05 ? ? ? ? 4c 8d 0d ? ? ? ? 33 c0"
#define GET_ENTITY_LIST "48 8b 1d ? ? ? ? 48 89 1d ? ? ? ? 4c 63 b3"
#define GET_GLOBAL_VARS "48 89 15 ? ? ? ? 48 89 42"
#define GET_LOCAL_PLAYER_CONTROLLER "48 8b 05 ? ? ? ? 41 89 be"

namespace file_log
{
	inline std::mutex g_mutex;
	inline std::ofstream g_stream;
	inline std::filesystem::path g_path;

	inline std::filesystem::path default_path()
	{
		wchar_t module_path[MAX_PATH]{};
		if (GetModuleFileNameW(nullptr, module_path, MAX_PATH) > 0)
		{
			std::filesystem::path exe(module_path);
			return exe.parent_path() / "badsync_webradar.log";
		}
		return std::filesystem::current_path() / "badsync_webradar.log";
	}

	inline bool init(const std::filesystem::path& path = {})
	{
		std::lock_guard lock(g_mutex);
		g_path = path.empty() ? default_path() : path;

		std::error_code ec;
		std::filesystem::create_directories(g_path.parent_path(), ec);

		g_stream.open(g_path, std::ios::out | std::ios::app);
		if (!g_stream.is_open())
			return false;

		const auto now = std::time(nullptr);
		std::tm local_tm{};
		localtime_s(&local_tm, &now);
		char time_buf[64]{};
		std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", &local_tm);
		g_stream << "\n========== " << time_buf << " session start ==========\n";
		g_stream.flush();
		return true;
	}

	inline const std::filesystem::path& path()
	{
		return g_path;
	}

	inline void write(const char* level, const char* message)
	{
		std::lock_guard lock(g_mutex);

		const auto now = std::time(nullptr);
		std::tm local_tm{};
		localtime_s(&local_tm, &now);
		char time_buf[32]{};
		std::strftime(time_buf, sizeof(time_buf), "%H:%M:%S", &local_tm);

		char line[2048]{};
		std::snprintf(line, sizeof(line), "[%s] [%s] %s\n", time_buf, level, message);

		// GUI app often has no console — printf may go nowhere
		std::fputs(line, stdout);
		std::fflush(stdout);

		if (g_stream.is_open())
		{
			g_stream << line;
			g_stream.flush();
		}
	}

	inline void writef(const char* level, const char* fmt, ...)
	{
		char message[1536]{};
		va_list args;
		va_start(args, fmt);
		std::vsnprintf(message, sizeof(message), fmt, args);
		va_end(args);
		write(level, message);
	}
}

#define LOG_INFO(str, ...) file_log::writef("info", str, __VA_ARGS__)
#define LOG_WARNING(str, ...) file_log::writef("warning", str, __VA_ARGS__)
#define LOG_ERROR(str, ...) \
	do { \
		const auto filename = std::filesystem::path(__FILE__).filename().string(); \
		file_log::writef("error", "[%s:%d] " str, filename.c_str(), __LINE__, __VA_ARGS__); \
	} while (0)

#define INIT_STEP(name, expr) \
	if (!(expr)) \
	{ \
		std::this_thread::sleep_for(std::chrono::seconds(5)); \
		return {}; \
	} \
	LOG_INFO(name " initialization completed")
