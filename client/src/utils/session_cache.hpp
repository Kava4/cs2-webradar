#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

struct session_cache_t
{
	uint32_t version = 2;
	uint32_t pid = 0;
	uint64_t process_dtb = 0;
	uint64_t system_cr3 = 0;
	uint64_t process_peb = 0;
	uint64_t process_eprocess = 0;
	bool five_level = false;
	int64_t created_utc = 0;
	int64_t ttl_seconds = 7200; // 2 hours

	// Kernel discovery (survives CS2 restart; invalidated on ntos base / PE stamp change)
	uint64_t phys_ntoskrnl = 0;
	uint64_t ntos_va = 0;
	uint32_t ntos_size_of_image = 0;
	uint32_t ntos_timedatestamp = 0;
	uint32_t ntos_entry_rva = 0;
};

namespace session_cache
{
	std::filesystem::path path();
	bool save(const session_cache_t& cache, std::string& error_out);
	std::optional<session_cache_t> load(std::string& error_out);
	bool is_fresh(const session_cache_t& cache);
	bool pid_alive(uint32_t pid, const char* exe_name = "cs2.exe");
	// Kernel fields usable even if CS2 PID changed (same boot / same ntos).
	bool has_kernel_hint(const session_cache_t& cache);
}
