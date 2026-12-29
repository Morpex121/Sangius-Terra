# Спека C-1A-seams — швы каста (продолжение 1A)

Зона: Runes/RuneCasterComponent.*, Runes/ResonanceComponent.*, Magic/CastPresentationComponent.*.
Зависит: G1A-core ✓ (импульс=3, потолок 15, Chain[15]). Канон не читать (бриф §10).
Решения владельца: Gebo×5 = явный режим ритуала; авто-скорость табличная.

## 1. Публичный RefundChannel(float) вместо friend-хука
- ResonanceComponent: добавить public `void RefundChannel(float Amount)` — finite-check,
  raw-channel units, exactly-once, broadcast OnResonanceChanged, БЕЗ clamp потолка
  восстановления (легитимный pre-cast канал может превышать ceiling), сохранять резервации.
- RuneCasterComponent::RefundPresentationResonance (cpp:538) сейчас мутирует private
  CurrentChannel через friendship без broadcast. Перевести на RefundChannel; убрать friend.
- CastPresentationComponent.cpp:208 вызывает RefundPresentationResonance(Refunded) — сохранить.
- Тест: Presentation.RitualInterrupt (refund counted, no double refund) остаётся зелёным;
  добавить проверку broadcast OnResonanceChanged при возврате.

## 2. Явный режим ритуала
- Добавить осознанный запуск ритуала (API/вход) при RitualMaxChain >= ChainLength и
  доступном канале; НЕ переопределять табличный ResolveSpeed для авто-пути.
- Gebo×5 при резонансе 200+ (RitualMaxChain=15) доступен как ритуал; при <200 ритуал закрыт
  таблицей — это канон, не дефект.
- Тест: новый Game.Magic.CastLimits.ExplicitRitual (доступен при RitualMaxChain≥len, отказ иначе).

## 3. Production cursor room reservation
- RuneCasterComponent.cpp CastAtCursor: RoomReservationId стартует 0, резервация не создаётся;
  RunePhysicsTestRoom::DispatchAuthenticatedCast требует nonzero reservation → production
  cursor-каст не проходит authenticated room entry (source-анализ Tina, не executed fail).
- Создать ReserveRoomSpend перед dispatch, commit при успехе, release при неудаче (зеркало
  тест-адаптера). Сохранить epoch/revision аутентификацию.
- Тест: FullRoom.F3c.ActualCaster.* остаётся зелёным; добавить production-cursor reservation test.

## 4. ApplyCast observation hook (~30 строк + делегат)
- RunePhysicsComponent.cpp ApplyCast: публиковать ровно один раз после commitment: финальная
  цепочка, cast/source identity, материал/фаза/среда цели, predicted (PreviewFieldState) vs
  фактический committed delta, скорость, payment context. Отдельно от cosmetic admission.
- FRuneCastContext (RunePhysicsTypes.h) не имеет caster identity — добавить.
- Садятся: прогрессия-свидетельства (LOG-32), журнал рун, летопись, эхо.
- ВНИМАНИЕ: RunePhysicsComponent.cpp общий с гейтом 2 (Stellar) — последовательное владение.

## Гейты
Presentation.RitualInterrupt, CastLimits.*, FullRoom.F3c.*, новые ExplicitRitual +
reservation + observation. RESULT=0. Отчёт: «тест изменён под LOG-37» где применимо.