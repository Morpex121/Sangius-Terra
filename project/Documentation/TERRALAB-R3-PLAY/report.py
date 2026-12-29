from layout import *
from front import front,modules
def finish(idea,analysis,detail):
 m,a=assess()
 rows=survey()
 assert len(rows)==8 and len(a)==41
 extend(rows)
 assert len(lab)==20
 base=front(m,a,rows,idea)
 cards=''.join(pic(x['id'],x['name']) for x in rows)
 mapdata=table(['Точка','Цель X / Y, м','В точке','Опора','Попадание · effect','Высота Z, м'],[(x['name'],x['xy'],'да' if x['near'] else 'нет','да' if x['stable'] else 'нет данных',x['cast'],num(x['loc'][-1][2]/100) if x['loc'] else '—') for x in rows])
 details=table(['Сценарий','Версия','FPS','p50','p95','p99','Пик','>33 мс','GT p95','GPU p95','Разрушения','Огонь','Тела¹','Отброшено¹'],[(v['id'],v['build'],*(num(v[k]) for k in ['fps','p50','p95','p99','worst']),v['above33'],num(v['gt95']),num(v['gpu95']),v['breaks'],v['fire'],v['contacts'],v['dropped']) for v in m])
 runlist=table(['ID','Проверка','PID','Секунды','Предупр.','Ошибки','Лог на этой машине'],[(v['id'],v['test']+' · '+v.get('state','') if v['test'] else 'Клиент · выход 0',v['pid'],num(v['duration']),v['warnings'],v['errors'],f'<a href="file:///{v["log"]}">game.log</a>') for v in a])
 source=stamp.split('-')[0]
 release=Path('../TerraLab-NY-2027-Win64-R3-Play')
 files=json.loads(read(D/'release.json'))
 assert {p.relative_to(release).as_posix():sha(p) for p in release.rglob('*') if p.is_file()}==files
 payload=base+f"""
<section id="map"><small>03　/　Сид 1337 · диаметр 1024 м</small><h2>За пределами стартовой площадки</h2>
<p>Размер чанка 32 м. При старте зарегистрирован 861 чанк, из них 25 с коллизией. По мере движения игра может добавлять опору. Доля стартовых коллайдеров не показывает процент доступной карты.</p>
{read(B/'map.html')}
{mapdata}
<p>В отдельных процессах с фиксированным шагом 60 Гц команда BugItGo задаёт позицию над зоной. Затем Walk снимает режим полёта. Первый NZoneMeadow оставлен в журнале как проверка методики, в оценку он не входит. Затем контроллер пытается применить Fehu. Проверка точки требует отклонения по горизонтали меньше 3 м в двух поздних снимках. Для опоры нужны ходьба, вертикальная скорость меньше 1 см/с и разница высоты меньше 1 см. Effect 1 означает зарегистрированный эффект заклинания. Температурная реакция конкретного материала требует отдельного измерения.</p>
<p>{detail}</p>
<p class="muted">Точки охватывают разные условия, но восемь проб не доказывают непрерывное прохождение по всему диску. Диагностическое перемещение не проверяет дорогу, возврат или сохранность оставленных объектов. Центры и границы зон взяты из docs/data/world/zones.csv и anchors.csv.</p>
<details><summary>Посмотреть кадры удалённых зон</summary><div class="pair">{cards}</div></details></section>
<section id="speed"><small>04　/　Производительность</small><h2>Что произошло с рывками</h2>
<p>{analysis}</p>
<p>В R3 поиск флага TerraTrace проходил по всей командной строке для каждой пары с теплообменом. В Play проверка вынесена из цикла пар. Подсветка вторичного нагрева читает изменение температуры после контакта с огнём. Радиус, число пар, урон и импульс для этого изменения не урезались.</p>
{perf(m)}
<p>Три запуска на режим для каждой версии. В таблице медианы по трём запускам и максимальный пик Play. Время в мс. p95 — граница, в которую укладываются 95% кадров. Для 60 FPS бюджет одного кадра около 16,7 мс. На графике горизонтальная ось показывает номер кадра, вертикальная — его длительность. Меньше лучше.</p>
<details><summary>Все 24 профиля · 3600 кадров</summary>{details}<p class="muted">¹ Максимальные записанные значения alive и накопительного droppedTotal. Ноль также возможен без сообщения счётчика. GT — игровой поток. В столбце «Огонь» число записей IGNITION.</p></details>
<p class="muted">i5-10200H · RTX 3060 Laptop 6 ГБ · 1280×720 · D3D12 · RenderOffScreen · без звука. F — покой и диагностические вызовы. V — ввод Q по рельефу. Сценарии сверены по SHA256. Кадры после нажатия могут различаться по позиции и числу тел. У автоматизации длинная командная строка. Выигрыш в этом сценарии нельзя переносить на обычную сессию один к одному.</p></section>
{read(B/'plan.html')}
<section id="logs"><small>06　/　Протокол</small><h2>Что проверено на этой версии</h2>
<p>Клиент запускался без редактора. Программный ввод через контроллер отличается от ручной игры. Для встроенной автоматизации проверены статусы JSON. У остальных запусков проверены метка, карта, D3D12, отсутствие фатального сбоя и выход. Отсутствие падения само по себе не подтверждает игровую функцию.</p>
<p>В логах встречаются предупреждения о ресурсах ввода и сообщения об отсутствии HTML-шаблона UE. Результаты автоматизации читаются из report/index.json. Это не приёмка релиза.</p>
<details><summary>Все запуски и локальные журналы</summary>{runlist}</details>
<details><summary>Происхождение и границы</summary><p>Коммит <code>{source}</code><br>Метка <code>{stamp}</code><br>SHA256 Game/Binaries/Win64/Game.exe <code>{read(D/'exe.sha256')}</code></p><p>Поставка проверена по {len(files)} файлам. Первые две упаковки Play B1 и B2 сохранили устаревшую метку и не публиковались. C1 остановлен до UAT из-за параметра команды записи. Для C2 номер передаётся файлом зависимости UBT. Ветку master не меняли. Предыдущая проверенная R3 остаётся рядом.</p></details></section>
<footer>Sangius Terra · Центральная интеграция · 21.12.2026 · Внутренний отчёт для владельца</footer>
<dialog id="lightbox"><button aria-label="Закрыть">×</button><img id="big" alt=""></dialog>
<script>const profiles={json.dumps([{k:r[k] for k in ('id','build','series','fps','p95','above33','breaks')} for r in m])};
{read(B/'report.js')}</script></body></html>"""
 out=Path('../TerraLab-R3-Play-Report.html')
 if out.exists():assert read(out)==payload.replace('\r\n','\n')
 else:
  with out.open('x',encoding='utf8') as f:f.write(payload)
 checks=B/'checks.json'
 assert not checks.exists() or checks.stat().st_size==0
 with checks.open('w',encoding='utf8') as f:json.dump(dict(source=source,stamp=stamp,report_sha256=sha(out),areas=rows,runs=a,profiles=m,release=files,scores=[(score(x),marks(x)) for x in (systems,modules,lab,rpg)]),f,ensure_ascii=False,indent=2)
 print(out,out.stat().st_size,[score(x) for x in (systems,modules,lab,rpg)])
if __name__=='__main__':finish(*json.loads(read(B/'observations.json')))
