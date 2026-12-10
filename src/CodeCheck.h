#pragma once

#include <Windows.h>
#include "PCH.h"
#include <cstdint>
#include <cstring>
#include "CallContext.h"

namespace CodeCheck
{
	inline std::uintptr_t CallTarget(std::uintptr_t site)
	{
		if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) return 0;
		std::int32_t displacement;
		std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
		return site + 5 + displacement;
	}

	// Устанавливаем хуки только в загруженном коде: SteamStub может шифровать EXE на диске.
	class CallSites
	{
	public:
		explicit CallSites(std::uintptr_t base) : base_(base) {}

		template <class Context>
		static std::uintptr_t FindCall(const char* name, std::uintptr_t caller, Context, std::uintptr_t end = 0)
		{
			const auto size = CallRangeSize(caller, end);
			if (!size) {
				logger::warn("Floating Damage: {}: invalid call search range; hook skipped", name);
				return 0;
			}
			std::uintptr_t match{};
			for (auto i = Context::before; i + 5 + Context::after <= size; ++i) {
				const auto site = caller + i;
				if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8 || !Context::Match(site)) continue;
				if (match) {
					logger::warn("Floating Damage: {}: ambiguous call context; hook skipped", name);
					return 0;
				}
				match = site;
			}
			if (match) return match;
			logger::warn("Floating Damage: {}: call context not found; hook skipped", name);
			return 0;
		}

		// На проверенном смещении сохраняем прежнюю цель call, даже если она уже заменена.
		template <class Hook, class Context>
		void WriteCall(const char* name, std::uintptr_t caller, std::uintptr_t callee,
			std::uintptr_t verifiedOffset, Context context, std::uintptr_t end = 0) const
		{
			const auto site = verifiedOffset ? caller + verifiedOffset : FindCall(name, caller, context, end);
			if (!site) return;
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

	private:
		static std::uintptr_t CallRangeSize(std::uintptr_t caller, std::uintptr_t end)
		{
			if (!end) {
				DWORD64 base{};
				const auto* entry = ::RtlLookupFunctionEntry(caller, &base, nullptr);
				if (!entry || base + entry->BeginAddress != caller) return 0;
				end = base + entry->EndAddress;
			}
			return end > caller && end - caller <= 0x4000 ? end - caller : 0;
		}

		std::uintptr_t base_;
	};
}
