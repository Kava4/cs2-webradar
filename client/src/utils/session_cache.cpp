#include "pch.hpp"
#include "session_cache.hpp"

#include <tlhelp32.h>

namespace
{
	std::filesystem::path exe_dir()
	{
		wchar_t path[MAX_PATH]{};
		GetModuleFileNameW(nullptr, path, MAX_PATH);
		return std::filesystem::path(path).parent_path();
	}

	bool equals_ignore_case_local(const std::string_view a, const std::string_view b)
	{
		return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
			[](const char x, const char y)
			{
				return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
			});
	}
}

std::filesystem::path session_cache::path()
{
	return exe_dir() / "session_cache.json";
}

bool session_cache::save(const session_cache_t& cache, std::string& error_out)
{
	try
	{
		nlohmann::json j;
		j["version"] = cache.version;
		j["pid"] = cache.pid;
		j["process_dtb"] = cache.process_dtb;
		j["system_cr3"] = cache.system_cr3;
		j["process_peb"] = cache.process_peb;
		j["process_eprocess"] = cache.process_eprocess;
		j["five_level"] = cache.five_level;
		j["created_utc"] = cache.created_utc;
		j["ttl_seconds"] = cache.ttl_seconds;
		j["phys_ntoskrnl"] = cache.phys_ntoskrnl;
		j["ntos_va"] = cache.ntos_va;
		j["ntos_size_of_image"] = cache.ntos_size_of_image;
		j["ntos_timedatestamp"] = cache.ntos_timedatestamp;
		j["ntos_entry_rva"] = cache.ntos_entry_rva;
		// Human-readable mirrors (optional)
		j["system_cr3_hex"] = std::format("0x{:X}", cache.system_cr3);
		j["process_dtb_hex"] = std::format("0x{:X}", cache.process_dtb);
		j["phys_ntoskrnl_hex"] = std::format("0x{:X}", cache.phys_ntoskrnl);
		j["ntos_va_hex"] = std::format("0x{:X}", cache.ntos_va);

		const auto p = path();
		std::ofstream out(p, std::ios::binary | std::ios::trunc);
		if (!out)
		{
			error_out = "Failed to write " + p.string();
			return false;
		}
		out << j.dump(2);
		LOG_INFO("session cache saved: %s (pid=%u dtb=0x%llX cr3=0x%llX phys_ntos=0x%llX)",
			p.string().c_str(), cache.pid,
			static_cast<unsigned long long>(cache.process_dtb),
			static_cast<unsigned long long>(cache.system_cr3),
			static_cast<unsigned long long>(cache.phys_ntoskrnl));
		return true;
	}
	catch (const std::exception& e)
	{
		error_out = e.what();
		return false;
	}
}

std::optional<session_cache_t> session_cache::load(std::string& error_out)
{
	try
	{
		const auto p = path();
		if (!std::filesystem::exists(p))
		{
			error_out = "session_cache.json not found.";
			return std::nullopt;
		}

		std::ifstream in(p, std::ios::binary);
		if (!in)
		{
			error_out = "Failed to read " + p.string();
			return std::nullopt;
		}

		nlohmann::json j;
		in >> j;

		session_cache_t cache{};
		cache.version = j.value("version", 1u);
		cache.pid = j.value("pid", 0u);
		cache.process_dtb = j.value("process_dtb", 0ull);
		cache.system_cr3 = j.value("system_cr3", 0ull);
		cache.process_peb = j.value("process_peb", 0ull);
		cache.process_eprocess = j.value("process_eprocess", 0ull);
		cache.five_level = j.value("five_level", false);
		cache.created_utc = j.value("created_utc", 0ll);
		cache.ttl_seconds = j.value("ttl_seconds", 7200ll);
		cache.phys_ntoskrnl = j.value("phys_ntoskrnl", 0ull);
		cache.ntos_va = j.value("ntos_va", 0ull);
		cache.ntos_size_of_image = j.value("ntos_size_of_image", 0u);
		cache.ntos_timedatestamp = j.value("ntos_timedatestamp", 0u);
		cache.ntos_entry_rva = j.value("ntos_entry_rva", 0u);

		// Allow kernel-only caches (version 2+) without process_dtb yet.
		if (cache.pid == 0 && cache.process_dtb == 0 && !has_kernel_hint(cache))
		{
			error_out = "session_cache.json is incomplete.";
			return std::nullopt;
		}

		return cache;
	}
	catch (const std::exception& e)
	{
		error_out = e.what();
		return std::nullopt;
	}
}

bool session_cache::is_fresh(const session_cache_t& cache)
{
	if (cache.created_utc <= 0 || cache.ttl_seconds <= 0)
		return true;

	const auto now = std::chrono::duration_cast<std::chrono::seconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
	return (now - cache.created_utc) <= cache.ttl_seconds;
}

bool session_cache::has_kernel_hint(const session_cache_t& cache)
{
	return cache.system_cr3 != 0 || cache.phys_ntoskrnl != 0;
}

bool session_cache::pid_alive(const uint32_t pid, const char* exe_name)
{
	const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE)
		return false;

	PROCESSENTRY32 pe{};
	pe.dwSize = sizeof(pe);
	bool found = false;
	if (Process32First(snap, &pe))
	{
		do
		{
			if (pe.th32ProcessID != pid)
				continue;
			if (exe_name && !equals_ignore_case_local(pe.szExeFile, exe_name))
				continue;
			found = true;
			break;
		} while (Process32Next(snap, &pe));
	}
	CloseHandle(snap);
	return found;
}
