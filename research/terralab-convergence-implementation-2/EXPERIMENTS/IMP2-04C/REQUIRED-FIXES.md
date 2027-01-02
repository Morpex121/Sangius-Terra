# REQUIRED-FIXES — IMP2-04C (от B 03B и координатора)

| id | severity | статус на 90ca8b9 | обязательное действие |
|---|---|---|---|
| P0-1 stale ResumeBits/cursor теряет bit | P0 | **FIXED** (0/5000, minimal 3,3,3,3) | принять rewalk или заменить на per-edge bit cursor; не включать bound без решения |
| P1-1 DeferredEdges вакуумный | P1 | **FIXED** (183/195/199873) | — |
| P1-2 CountLostOrInconsistent false positive | P1 | **FIXED** (0/0) | — |
| P1-3 resume debt age | P1 | **FIXED** (debt aged; mixed alias оставлен) | удалить legacy mixed alias в следующем окне (если тесты переведены) |
| P1-4 services vs enqueues cap | P1 | **PARTIAL** (померено 64/127; cap не введён) | решить по cap enqueues + fairness тест |
| P2-1 C11 label | P2 | **FIXED** (в 02C уже был int(!Ok)) | — |
| P2-2 SliceRouter retry | P2 (P0 при включении bound) | **BLOCKED** (cross-owner) | добавить retry-путь в SliceRouter ДО включения bound |
| P2-3 "served once" формулировка | P2 | **PARTIAL (документировано)** | переформулировано «each bit crosses each vertex once» |
