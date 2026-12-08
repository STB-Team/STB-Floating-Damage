#pragma once

#include <Windows.h>
#include "PCH.h"
#include <cstdint>
#include <cstring>
#include <optional>
#include <iterator>

namespace CodeCheck
{
	enum class Foreign { Skip, Chain };

	inline std::uintptr_t CallTarget(std::uintptr_t site)
	{
		if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) return 0;
		std::int32_t displacement;
		std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
		return site + 5 + displacement;
	}

	// ID указывает на функцию, но смещения инструкций различаются между SE и AE.
	// Ищем ванильный вызов в образе того же EXE с диска, а проверяем и меняем живой код.
	class CallSites
	{
	public:
		explicit CallSites(std::uintptr_t base) : base_(base)
		{
			wchar_t path[32768];
			const auto length = ::GetModuleFileNameW(reinterpret_cast<HMODULE>(base), path, std::size(path));
			if (!length || length == std::size(path)) return;
			const auto file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
			if (file == INVALID_HANDLE_VALUE) return;
			const auto mapping = ::CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
			::CloseHandle(file);
			if (mapping) {
				image_ = ::MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
				::CloseHandle(mapping);
			}
		}
		~CallSites() { if (image_) ::UnmapViewOfFile(image_); }
		CallSites(const CallSites&) = delete;
		CallSites& operator=(const CallSites&) = delete;

		std::uintptr_t FindCall(std::uintptr_t caller, std::uintptr_t callee, Foreign foreign, std::uintptr_t end = 0) const
		{
			if (!end) {
				DWORD64 base{};
				const auto* entry = ::RtlLookupFunctionEntry(caller, &base, nullptr);
				if (!entry || base + entry->BeginAddress != caller) return 0;
				end = base + entry->EndAddress;
			}
			if (end <= caller || end - caller > 0x4000) return 0;
			const auto size = end - caller;
			if (image_) {
				const auto delta = reinterpret_cast<std::uintptr_t>(image_) - base_;
				const auto clean = UniqueCall(caller + delta, size, callee + delta);
				if (!clean) return 0;
				if (*clean) {
					const auto site = *clean - delta;
					const auto dst = CallTarget(site);
					if (dst == callee || (dst && foreign == Foreign::Chain)) return site;
					logger::warn("CodeCheck: incompatible call at RVA {:#x}; hook skipped", site - base_);
					return 0;
				}
			}
			// Без эталона допустим только прежний поиск точного ванильного вызова.
			return UniqueCall(caller, size, callee).value_or(0);
		}

		template <class Hook>
		void WriteCallAt(const char* name, std::uintptr_t site, std::uintptr_t callee) const
		{
			const auto dst = CallTarget(site);
			if (!dst) {
				logger::warn("Floating Damage: {} at RVA {:#x}: expected E8, found {:02x}; hook skipped",
					name, site - base_, *reinterpret_cast<const std::uint8_t*>(site));
				return;
			}
			Hook::original = SKSE::GetTrampoline().write_call<5>(site, Hook::Run);
			logger::info("Floating Damage: {} at RVA {:#x}: {} target {:#x}", name, site - base_,
				dst == callee ? "vanilla" : "chained previous", dst);
		}

		template <class Hook>
		void WriteCall(const char* name, std::uintptr_t caller, std::uintptr_t callee, std::uintptr_t end = 0) const
		{
			if (const auto site = FindCall(caller, callee, Foreign::Chain, end))
				WriteCallAt<Hook>(name, site, callee);
			else
				logger::warn("Floating Damage: {} call unavailable; hook skipped", name);
		}

	private:
		static std::optional<std::uintptr_t> UniqueCall(std::uintptr_t caller, std::uintptr_t size, std::uintptr_t callee)
		{
			std::uintptr_t match{};
			for (auto site = caller; site + 5 <= caller + size; ++site) {
				if (CallTarget(site) != callee) continue;
				if (match) return std::nullopt;
				match = site;
			}
			return match;
		}

		std::uintptr_t base_;
		const void* image_{};
	};
}
