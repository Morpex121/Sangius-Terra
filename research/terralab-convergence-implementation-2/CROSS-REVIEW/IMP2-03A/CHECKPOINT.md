# CHECKPOINT — IMP2-03A (старт 12:44, упаковка 13:00 +05; дедлайн 13:10)

- 02A переупакован: `TL-IMP2-02A-RECOVERED.zip` SHA256 `66fe2828…92e3`, 27/27 sums OK, source не менялся.
- Ревью 02B: 2×P0 (receipt до эффекта; ledger не переживает restart), 3×P1 (step-size тест не инвариант;
  untagged call-sites; data race TSan), 5×P2 (scope-алиасинг/ревизия без записи; счётчики отказов;
  миграция R-05/roundtrip; комментарий NaN magical; Duplicate не реконсилит тело).
- Подтверждено: 18/18 canon, 18/18 legacy (репродукция B), 24/24 adversarial-проб A, 6/6 misc,
  3/3 receipt→effect, TSan 5 warnings, минимальный репродьюсер P0.
- Моя ветка `terralab/convergence-impl-2-persistence` @ `4ab647e0` не менялась; зеркало `0c4a83f4`, porcelain=0.
- Ветка B не изменялась (в песочнице её нет; только приложенные файлы). Push не выполнялся.
