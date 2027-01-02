# CHECKPOINT IMP2-02A (T+30, 2027-01-02T12:12:xx+05)
- 01A переупакован как TL-IMP2-01A-RECOVERED.zip (bundle.lock удалён, SHA256SUMS перегенерирован).
- Ветка terralab/convergence-impl-2-persistence @ 74515e361efddc07066bc87dd329d41ed30f3be5.
- План 02A: platform backend (POSIX/Windows) — вынести syscalls в IFsBackend с двумя реализациями,
  убрать #error под _WIN32, добавить Windows backend (CreateFile/FlushFileBuffers/MoveFileEx/ReplaceFile,
  LockFileEx, FindFirstFile). Cross-compile mingw если доступен, иначе NOT_RUN.
- Worker: bounded queue по bytes/count, batching, backpressure, shutdown, error propagation;
  статусы Pending/Committed/Durable/Retryable/Failed; enqueue latency отдельно от flush.
- Journal authoritative, sidecar derived; reconciliation после crash; orphan policy open (owner decision).
