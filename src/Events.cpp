#include "PCH.h"
#include <deque>
#include "Events.h"
#include "FloatingDamageBridge.h"

#include <cmath>
#include "CodeCheck.h"

namespace Events
{
	namespace
	{
		using namespace RE;
		using FloatingDamageBridge::Event;
		using FloatingDamageBridge::Kind;
		constexpr auto health = ActorValue::kHealth;

		struct Scope;
		thread_local Scope* current = nullptr;
		struct Scope
		{
			Actor* actor;
			Event event;
			Scope* parent = current;
			float reported = 0.f;
			bool scopeReportsHealth;
			Scope(Actor* target, Event metadata, bool reportHealth) : actor(target), event(metadata), scopeReportsHealth(reportHealth) { current = this; }
			~Scope() { current = parent; }
		};

		void Publish(Actor& target, Event event, float before, float after, bool allowGain = false)
		{
			const float delta = after - before;
			if (!std::isfinite(delta) || (delta >= 0.f && (!allowGain || delta == 0.f)) || event.targetDead) return;
			event.target = target.GetHandle();
			if (delta > 0.f) event.kind = Kind::kHeal;
			event.amount = delta > 0.f ? delta : std::min(-delta, std::max(0.f, before));
			if (event.amount > 0.f) FloatingDamageBridge::Push(event);
		}

		// DoHitMe рассылает TESHitEvent до списания здоровья. ALD может списать
		// здоровье вне Scope: связываем реальный выстрел по обоим участникам.
		struct RangedHits final : BSTEventSink<TESHitEvent>
		{
			using Clock = std::chrono::steady_clock;
			struct Entry { ActorHandle target; Event hit; Clock::time_point when; };
			std::mutex lock;
			std::deque<Entry> hits;

			BSEventNotifyControl ProcessEvent(const TESHitEvent* hit, BSTEventSource<TESHitEvent>*) override
			{
				if (hit && hit->target && hit->cause) {
					const auto* weapon = TESForm::LookupByID<TESObjectWEAP>(hit->source);
					auto* target = hit->target->As<Actor>();
					auto* cause = hit->cause->As<Actor>();
					if (target && cause && weapon && (weapon->IsBow() || weapon->IsCrossbow())) {
						Event e;
						if (current && current->actor == target && current->event.weaponHit) e = current->event;
						e.weaponHit = true;
						e.attacker = cause->GetHandle();
						e.source = reinterpret_cast<std::uintptr_t>(weapon);
						e.blocked = hit->flags.any(TESHitEvent::Flag::kHitBlocked);
						e.sneak = hit->flags.any(TESHitEvent::Flag::kSneakAttack);
						std::scoped_lock guard(lock);
						if (hits.size() == 64) hits.pop_front();
						hits.push_back({ target->GetHandle(), e, Clock::now() });
					}
				}
				return BSEventNotifyControl::kContinue;
			}

			void Consume(ActorHandle target, Event& e)
			{
				std::scoped_lock guard(lock);
				const auto cutoff = Clock::now() - 250ms;
				while (!hits.empty() && hits.front().when < cutoff) hits.pop_front();
				for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
					if (it->target != target || it->hit.attacker != e.attacker ||
						(e.weaponHit && e.source != it->hit.source)) continue;
					if (!e.weaponHit) e = it->hit;
					hits.erase(std::next(it).base());
					break;
				}
			}
		};
		RangedHits rangedHits;

		using HitFn = void(Actor*, HitData&);
		template <int Site>
		struct Hit
		{
			static inline REL::Relocation<HitFn> original;
			static void Run(Actor* target, HitData& hit)
			{
				if (!target || hit.flags.any(HitData::Flag::kPredictDamage)) return original(target, hit);
				Event e;
				e.attacker = hit.aggressor;
				e.critical = hit.flags.any(HitData::Flag::kCritical);
				e.blocked = hit.flags.any(HitData::Flag::kBlocked);
				e.sneak = hit.flags.any(HitData::Flag::kSneakAttack);
				e.power = hit.flags.any(HitData::Flag::kPowerAttack);
				e.hasPoint = hit.hitPosition.x != 0.f || hit.hitPosition.y != 0.f || hit.hitPosition.z != 0.f;
				e.point = hit.hitPosition;
				if (const auto source = hit.sourceRef.get()) {
					if (auto* projectile = source->As<Projectile>()) {
						for (const auto* impact : projectile->GetProjectileRuntimeData().impacts) {
							if (!impact || impact->collidee.get().get() != target) continue;
							const auto& point = impact->desiredTargetLoc;
							if (point.x == 0.f && point.y == 0.f && point.z == 0.f) continue;
							e.point = point;
							e.hasPoint = true;
							break;
						}
					}
				}
				e.weaponHit = true;
				e.source = reinterpret_cast<std::uintptr_t>(hit.weapon);
				Scope scope(target, e, false);
				original(target, hit);
			}
		};

		using DamageFn = void(Actor*, ACTOR_VALUE_MODIFIER, ActorValue, float, Actor*);
		template <int Site>
		struct Damage
		{
			static inline REL::Relocation<DamageFn> original;
			static void Run(Actor* target, ACTOR_VALUE_MODIFIER modifier, ActorValue av, float amount, Actor* attacker)
			{
				if (!target || av != health || modifier != ACTOR_VALUE_MODIFIER::kDamage || amount >= 0.f)
					return original(target, modifier, av, amount, attacker);
				Event e;
				if (current && current->actor == target) e = current->event;
				if (attacker && !e.attacker) e.attacker = attacker->GetHandle();
				e.targetDead = target->IsDead();
				const float before = target->AsActorValueOwner()->GetActorValue(health);
				original(target, modifier, av, amount, attacker);
				const float after = target->AsActorValueOwner()->GetActorValue(health);
				if (after < before && e.attacker && ((!current || current->actor != target) || e.weaponHit)) {
					const bool dead = e.targetDead;
					rangedHits.Consume(target->GetHandle(), e);
					e.targetDead = dead;
				}
				if (current && current->actor == target && current->scopeReportsHealth) current->reported += after - before;
				Publish(*target, e, before, after);
			}
		};

		Kind Classify(const ActiveEffect& effect)
		{
			const auto* base = effect.GetBaseObject();
			if (!base) return Kind::kMagic;
			// В Skyrim.esm перки топоров и баш Тарча используют разные эффекты кровотечения.
			switch (base->GetFormID()) {
			case 0x000C367A:  // PerkBleedingDamage
			case 0x0010582C:  // dunTargeOfTheBloodedME
				return Kind::kBleed;
			}
			if (effect.spell && effect.spell->IsPoison()) return Kind::kPoison;
			switch (base->data.resistVariable) {
			case ActorValue::kResistFire: return Kind::kFire;
			case ActorValue::kResistFrost: return Kind::kFrost;
			case ActorValue::kResistShock: return Kind::kShock;
			case ActorValue::kPoisonResist: return Kind::kPoison;
			case ActorValue::kDamageResist: return Kind::kPhysical;
			default: return Kind::kMagic;
			}
		}

		template <class F>
		void ObserveEffect(ActiveEffect& effect, Actor* target, F&& action, bool instantPotionHeal = false)
		{
			if (!target || (current && current->actor == target && current->event.source == reinterpret_cast<std::uintptr_t>(&effect))) return action();
			Event e;
			if (const auto caster = effect.GetCasterActor()) e.attacker = caster->GetHandle();
			e.kind = Classify(effect);
			e.dot = effect.duration > 0.f || (effect.spell && effect.spell->GetCastingType() == MagicSystem::CastingType::kConcentration);
			e.source = reinterpret_cast<std::uintptr_t>(&effect);
			e.targetDead = target->IsDead();
			const float before = target->AsActorValueOwner()->GetActorValue(health);
			Scope scope(target, e, true);
			action();
			const float after = target->AsActorValueOwner()->GetActorValue(health);
			const float delta = after - before;
			e.deferWhilePaused = instantPotionHeal && delta > scope.reported;
			Publish(*target, e, before, before + delta - scope.reported, true);
			if (scope.parent && scope.parent->actor == target && scope.parent->scopeReportsHealth) scope.parent->reported += delta;
		}

		template <class T>
		struct Modify
		{
			static inline REL::Relocation<void(T*, Actor*, float, ActorValue)> original;
			static void Run(T* effect, Actor* target, float amount, ActorValue av)
			{
				const auto* base = effect->GetBaseObject();
				if (av != health && (av != ActorValue::kNone || !base || (base->data.primaryAV != health && base->data.secondaryAV != health)))
					return original(effect, target, amount, av);
				// Potion Restore Health runs synchronously even from paused menus.
				// Tag the observed gain, not the requested amount or a Fortify Health buff.
				const auto* spell = effect->spell;
				const bool instantPotionHeal = amount > 0.f && effect->duration == 0.f && target && target->IsPlayerRef() &&
					base && !base->data.flags.any(EffectSetting::EffectSettingData::Flag::kRecover) &&
					spell && spell->GetSpellType() == MagicSystem::SpellType::kAlchemy && !spell->IsPoison() && !spell->IsFood();
				ObserveEffect(*effect, target, [&] { original(effect, target, amount, av); }, instantPotionHeal);
			}
			static void Install() { original = REL::Relocation<std::uintptr_t>(T::VTABLE[0]).write_vfunc(0x20, Run); }
		};

		template <class... A>
		struct AbsorbHealth
		{
			static inline REL::Relocation<void(AbsorbEffect*, A...)> original;
			static void Run(AbsorbEffect* effect, A... args)
			{
				const auto* base = effect->GetBaseObject();
				if (!base || base->data.primaryAV != health) return original(effect, args...);
				const auto caster = effect->GetCasterActor();
				// MagicTarget — вложенный базовый объект; GetTargetActor() в CommonLib не поправляет адрес.
				auto* ref = effect->target ? effect->target->GetTargetStatsObject() : nullptr;
				auto* target = ref ? ref->As<Actor>() : nullptr;
				const float before = caster && caster.get() != target ? caster->AsActorValueOwner()->GetActorValue(health) : 0.f;
				ObserveEffect(*effect, target, [&] { original(effect, args...); });
				if (caster && caster.get() != target) {
					Event e;
					e.source = reinterpret_cast<std::uintptr_t>(effect);
					e.dot = effect->duration > 0.f;
					const float after = caster->AsActorValueOwner()->GetActorValue(health);
					if (after > before) Publish(*caster, e, before, after, true);
				}
			}
		};

		template <class T>
		struct AbsorbSpell
		{
			static inline REL::Relocation<bool(MagicTarget*, Actor*, MagicItem*, const Effect*)> original;
			static bool Run(MagicTarget* target, Actor* caster, MagicItem* spell, const Effect* effect)
			{
				const auto ref = target->GetTargetStatsObject();
				auto* actor = ref ? ref->As<Actor>() : nullptr;
				const float before = actor ? actor->AsActorValueOwner()->GetActorValue(ActorValue::kMagicka) : 0.f;
				const bool absorbed = original(target, caster, spell, effect);
				if (absorbed && actor) {
					const float gained = actor->AsActorValueOwner()->GetActorValue(ActorValue::kMagicka) - before;
					if (gained > 0.f && std::isfinite(gained)) {
						Event e;
						e.target = actor->GetHandle();
						if (caster) e.attacker = caster->GetHandle();
						e.kind = Kind::kAbsorb;
						e.amount = gained;
						e.source = reinterpret_cast<std::uintptr_t>(spell);
						FloatingDamageBridge::Push(e);
					}
				}
				return absorbed;
			}
			static void Install() { original = REL::Relocation<std::uintptr_t>(T::VTABLE[4]).write_vfunc(0x0B, Run); }
		};

		struct Reflect
		{
			static inline REL::Relocation<void(Actor*, float, Actor*, bool)> original;
			static void Run(Actor* target, float amount, Actor* attacker, bool attack)
			{
				Event e;
				e.kind = Kind::kReflect;
				Scope scope(target, e, false);
				original(target, amount, attacker, attack);
			}
		};

		struct Drowning
		{
			static inline REL::Relocation<bool(Actor*, float, Actor*, bool)> original;
			static bool Run(Actor* target, float amount, Actor* attacker, bool attack)
			{
				Event e;
				e.kind = Kind::kDrowning;
				e.dot = true;
				e.source = reinterpret_cast<std::uintptr_t>(&Run);
				Scope scope(target, e, false);
				return original(target, amount, attacker, attack);
			}
		};

		struct CallOffsets
		{
			std::uintptr_t melee, projectile, projectileOther, reflect, damage, hitDamage, drowning;
		};

		constexpr CallOffsets VerifiedCallOffsets(REL::Version version)
		{
			// Смещения внутри вызывающих функций, сверенные с кодом каждой версии.
			if (version == REL::Version{ 1, 5, 97, 0 })
				return { 0x3C0, 0x272, 0x3A3, 0x3DC, 0x11D, 0x601, 0x8A3 };
			if (version == REL::Version{ 1, 6, 1170, 0 })
				return { 0x4A8, 0x269, 0x392, 0x4C4, 0x151, 0x70C, 0x8EE };
			if (version == REL::Version{ 1, 7, 104, 0 })
				return { 0x4A8, 0x269, 0x3AA, 0x4C4, 0x151, 0x70C, 0x8FD };
			return {};
		}
	}

	void ClearHits()
	{
		std::scoped_lock guard(rangedHits.lock);
		rangedHits.hits.clear();
	}

	void Install()
	{
		const auto hit = RELOCATION_ID(37633, 38586).address();
		const auto damage = RELOCATION_ID(37523, 38468).address();
		const auto combatHit = RELOCATION_ID(37673, 38627).address();
		const auto doDamage = RELOCATION_ID(36345, 37335).address();
		const CodeCheck::CallSites sites(REL::Module::get().base());
		const auto offsets = VerifiedCallOffsets(REL::Module::get().version());
		auto meleeOffset = offsets.melee;
		if (!meleeOffset && REL::Module::IsAE()) {
			// На других AE распознаем подготовку HitData независимо от текущей цели call.
			constexpr auto candidate = 0x4A8;
			constexpr std::uint8_t setup[]{ 0x48, 0x8D, 0x54, 0x24, 0x50, 0x48, 0x8B, 0xCF };
			if (std::memcmp(reinterpret_cast<const void*>(combatHit + candidate - sizeof(setup)), setup, sizeof(setup)) == 0 &&
				CodeCheck::CallTarget(combatHit + candidate))
				meleeOffset = candidate;
		}
		sites.WriteCall<Hit<0>>("melee", combatHit, hit, meleeOffset);
		sites.WriteCall<Hit<1>>("projectile", RELOCATION_ID(42943, 44123).address(), hit, offsets.projectile);
		sites.WriteCall<Hit<2>>("projectile2", RELOCATION_ID(43013, 44204).address(), hit, offsets.projectileOther);
		sites.WriteCall<Reflect>("reflect", combatHit, doDamage, offsets.reflect);
		// Для поиска ванильного вызова граница нужна за пределами первого диапазона unwind.
		sites.WriteCall<Damage<0>>("damage", doDamage, damage, offsets.damage, RELOCATION_ID(36346, 37336).address());
		sites.WriteCall<Damage<1>>("hit damage", hit, damage, offsets.hitDamage);
		const auto update = RELOCATION_ID(36357, 37348).address();
		if (offsets.drowning) {
			sites.WriteCall<Drowning>("drowning", update, doDamage, offsets.drowning);
		} else if (const auto breath = sites.FindVanillaCall("drowning anchor", update, RELOCATION_ID(25898, 26480).address())) {
			// Ищем DoDamage только сразу после расчета воздуха: второй вызов в Actor::Update про другой урон.
			sites.WriteCall<Drowning>("drowning", breath + 5, doDamage, 0, breath + 0x30);
		}
		Modify<ValueModifierEffect>::Install();
		Modify<DualValueModifierEffect>::Install();
		Modify<PeakValueModifierEffect>::Install();
		REL::Relocation<std::uintptr_t> absorb{ VTABLE_AbsorbEffect[0] };
		AbsorbHealth<>::original = absorb.write_vfunc(0x1B, AbsorbHealth<>::Run);
		AbsorbHealth<float>::original = absorb.write_vfunc(0x1D, AbsorbHealth<float>::Run);
		AbsorbSpell<Character>::Install();
		AbsorbSpell<PlayerCharacter>::Install();
		ScriptEventSourceHolder::GetSingleton()->AddEventSink<TESHitEvent>(&rangedHits);
	}
}
