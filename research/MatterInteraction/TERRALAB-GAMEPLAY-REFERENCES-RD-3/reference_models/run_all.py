"""RD-3 reference models runner: все модели + оракулы + mutation-контроли.

Запуск: python run_all.py   (из каталога reference_models)
Результаты: results/*.json. Stdlib only, детерминировано, seeds фиксированы.
HYPOTHETICAL_REFERENCE_MODELS_NOT_UE — не верификация runtime.
"""
import hashlib
import json
import os
import sys

import combat_model
import npc_memory_model
import structure_model

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")


def main() -> int:
    os.makedirs(RESULTS, exist_ok=True)
    summaries = [combat_model.run_all(), npc_memory_model.run_all(), structure_model.run_all()]
    ok = True
    for s in summaries:
        name = s["model"]
        path = os.path.join(RESULTS, f"{name}.json")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(s, f, indent=2, ensure_ascii=False, sort_keys=True)
        model_ok = (s["clean_all_pass"] and s["all_mutations_detected"]
                    and s["post_restore_all_pass"] and s["reproducible_match"])
        ok = ok and model_ok
        print(f"{name}: clean_all_pass={s['clean_all_pass']} "
              f"mutations_detected={s['all_mutations_detected']} "
              f"post_restore={s['post_restore_all_pass']} "
              f"reproducible={s['reproducible_match']} -> {'PASS' if model_ok else 'FAIL'}")
    aggregate = {
        "package": "TERRALAB-GAMEPLAY-REFERENCES-RD-3",
        "status": "HYPOTHETICAL_REFERENCE_MODELS_NOT_UE",
        "models": {s["model"]: {"sha256": s["reproducible_sha256"],
                                "clean_all_pass": s["clean_all_pass"],
                                "all_mutations_detected": s["all_mutations_detected"]}
                   for s in summaries},
        "all_pass": ok,
        "python": sys.version.split()[0],
    }
    with open(os.path.join(RESULTS, "aggregate.json"), "w", encoding="utf-8") as f:
        json.dump(aggregate, f, indent=2, ensure_ascii=False, sort_keys=True)
    print(f"ALL: {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
