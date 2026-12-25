#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <optional>
#include <vector>
#include <memory>
#include <algorithm>
#include <charconv>

#define NT_SUCCESS(status) (static_cast<long>(status) >= 0)

struct __system_handle_t
{
	unsigned long m_process_id;
	uint8_t m_object_type_number;
	uint8_t m_flags;
	uint16_t m_handle;
	void* m_object;
	ACCESS_MASK m_granted_access;
};

struct system_handle_info_t
{
	unsigned long m_handle_count;
	__system_handle_t m_handles[1];
};

class c_address;

class c_memory
{
public:
	~c_memory()
	{
		if (this->m_handle != nullptr && this->m_handle != INVALID_HANDLE_VALUE)
			CloseHandle(this->m_handle);
	}

	bool setup(std::string& error_out);
	// Usermode attach (OpenProcess / handle hijack) — no kernel driver
	bool run_loader(std::string& error_out);
	bool setup_from_session(std::string& error_out);
	bool loader_ready() const;
	bool run_driver_communication_test();

	std::optional<uint32_t> get_process_id(const std::string_view& process_name);
	std::optional<void*> hijack_handle();
	std::optional<c_address> find_pattern(const std::string_view& module_name, const std::string_view& pattern);
	std::pair<std::optional<uintptr_t>, std::optional<uintptr_t>> get_module_info(const std::string_view& module_name);

	bool read_t(const uintptr_t address, void* buffer, uintptr_t size)
	{
		return this->read_memory(reinterpret_cast<void*>(address), buffer, size);
	}

	template <typename t>
	t read_t(void* address)
	{
		t value{};
		this->read_memory(address, &value, sizeof(t));
		return value;
	}

	template <typename T>
	T read_t(const uintptr_t address) noexcept
	{
		T buffer{};
		this->read_memory(reinterpret_cast<void*>(address), &buffer, sizeof(T));
		return buffer;
	}

	template <>
	std::string read_t<std::string>(const uintptr_t address)
	{
		static const int length = 64;
		std::vector<char> buffer(length);

		this->read_memory(reinterpret_cast<void*>(address), buffer.data(), length);

		const auto& it = find(buffer.begin(), buffer.end(), '\0');

		if (it != buffer.end())
			buffer.resize(distance(buffer.begin(), it));

		return std::string(buffer.begin(), buffer.end());
	}

private:
	void* m_handle = nullptr;
	uint32_t m_id = 0;
	uint64_t m_process_peb = 0;

	bool read_memory(void* address, void* buffer, size_t size);
	bool attach_cs2(std::string& error_out);
	bool enable_debug_privilege();
	std::optional<uint64_t> query_process_peb(uint32_t pid);
};

inline const std::unique_ptr<c_memory> m_memory{ new c_memory() };
