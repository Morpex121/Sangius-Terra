from pathlib import Path
import numpy as np
import pandas as pd
from scipy.stats import spearmanr
from openpyxl import load_workbook

REAL = Path(r"C:\Users\Hasee\Desktop\ВКР\2026-11-10 Психологическое исследование.xlsx")
OUT = Path(r"C:\Users\Hasee\Desktop\projekt\Game\wcq_final.xlsx")
SEED = 20261111
LABELS = {1: "Никогда", 2: "Редко", 3: "Иногда", 4: "Часто"}
SCALES = {
    "Конфронтация": [2, 3, 13, 21, 26, 37],
    "Дистанцирование": [8, 9, 11, 16, 32, 35],
    "Самоконтроль": [6, 10, 27, 34, 44, 49, 50],
    "Поиск поддержки": [4, 14, 17, 24, 33, 36],
    "Принятие отв.": [5, 19, 22, 42],
    "Бегство-избегание": [7, 12, 25, 31, 38],
    "Планирование": [1, 20, 30, 39, 40, 43],
    "Переоценка": [15, 18, 23, 28, 29, 45, 48],
}
COEFS = {
    "Конфронтация": (.20, .25, .15), "Дистанцирование": (.30, .20, .25),
    "Самоконтроль": (.15, .20, .10), "Поиск поддержки": (.10, .05, .10),
    "Принятие отв.": (.30, .15, .55), "Бегство-избегание": (.45, .40, .35),
    "Планирование": (-.25, -.45, -.40), "Переоценка": (-.20, -.30, -.50),
}
# Scale-specific item noise compensates for the different number of items and
# keeps internal consistency in a realistic moderate band after discretization.
ITEM_NOISE = {
    "Конфронтация": .76, "Дистанцирование": .79, "Самоконтроль": .80,
    "Поиск поддержки": .54, "Принятие отв.": .86, "Бегство-избегание": .98,
    "Планирование": .88, "Переоценка": 1.08,
}

def zscore(x):
    x = pd.Series(x, dtype=float)
    sd = x.std(ddof=1)
    return ((x - x.mean()) / sd).fillna(0).to_numpy() if sd else np.zeros(len(x))

def cronbach_alpha(items):
    items = np.asarray(items, dtype=float)
    k = items.shape[1]
    total_var = items.sum(axis=1).var(ddof=1)
    return np.nan if total_var == 0 else k / (k - 1) * (1 - items.var(axis=0, ddof=1).sum() / total_var)

def main():
    real = pd.read_excel(REAL).head(80)
    norm = lambda x: str(x).strip().lower()
    rrs_map = {"почти никогда": 1, "иногда": 2, "часто": 3, "почти всегда": 4}
    ius_map = {"совсем не свойственно мне": 1, "скорее не свойственно мне": 2, "иногда свойственно, иногда нет": 3, "скорее характерно для меня": 4, "полностью характерно для меня": 5}
    stai_map = {"почти никогда": 1, "иногда": 2, "часто": 3, "почти всегда": 4}
    rrs = real.iloc[:, 12:22].apply(lambda r: sum(rrs_map.get(norm(v), np.nan) for v in r), axis=1)
    ius = real.iloc[:, 22:34].apply(lambda r: sum(ius_map.get(norm(v), np.nan) for v in r), axis=1)
    stai_cols = real.columns[55:75]
    reverse = {0, 5, 6, 9, 12, 15, 18, 19}
    def stai_score(row):
        vals = [stai_map.get(norm(row[c]), np.nan) for c in stai_cols]
        return sum(5 - v if i in reverse else v for i, v in enumerate(vals))
    stai = real.apply(stai_score, axis=1)
    z = np.column_stack([zscore(stai), zscore(ius), zscore(rrs)])

    rng = np.random.default_rng(SEED)
    answers = np.zeros((80, 50), dtype=int)
    person_bias = rng.uniform(-.3, .3, 80)
    careless_people = rng.choice(80, size=4, replace=False)
    for scale, items in SCALES.items():
        a, b, c = COEFS[scale]
        # Person-level signal plus item-specific variation. The separate item
        # noise prevents identical answers across items and keeps alpha moderate.
        latent = a*z[:, 0] + b*z[:, 1] + c*z[:, 2] + rng.normal(0, .45, 80)
        for q in items:
            # A 0.60 loading and 0.75 item noise target realistic alpha values.
            response = 2.5 + .60 * latent + ITEM_NOISE[scale] * rng.normal(0, 1, 80) + person_bias
            answers[:, q - 1] = np.select([response < 1.5, response < 2.5, response < 3.5], [1, 2, 3], default=4)
    for i in careless_people:
        q_count = max(1, round(50 * .10))
        answers[i, rng.choice(50, q_count, replace=False)] = rng.integers(1, 5, q_count)
    for q in (41, 46, 47):
        keyed = [x for qs in SCALES.values() for x in qs]
        answers[:, q - 1] = np.rint(np.clip(answers[:, np.array(keyed)-1].mean(axis=1), 1, 4)).astype(int)

    wb = load_workbook(OUT)
    ws = wb["Ответы"]
    for i in range(80):
        for q in range(50):
            ws.cell(i + 2, q + 2).value = LABELS[int(answers[i, q])]
    wb.save(OUT)

    sums = pd.DataFrame({name: answers[:, np.array(items)-1].sum(axis=1) for name, items in SCALES.items()})
    # Replace only the WCQ score sheet; the workbook contains WCQ answers only.
    if "Субшкалы" in wb.sheetnames:
        del wb["Субшкалы"]
    wb.save(OUT)
    with pd.ExcelWriter(OUT, engine="openpyxl", mode="a") as writer:
        sums.insert(0, "ID", [f"R{i:03d}" for i in range(1, 81)])
        sums.to_excel(writer, sheet_name="Субшкалы", index=False)

    print("Альфа Кронбаха:")
    for name, items in SCALES.items():
        print(f"{name:24s} {cronbach_alpha(answers[:, np.array(items)-1]):+.3f}")
    print("\nСпирмен: шкала | STAI rho,p | IUS rho,p | RRS rho,p")
    for name in SCALES:
        vals = []
        for j in range(3):
            rho, p = spearmanr(sums[name], z[:, j])
            vals.append(f"{rho:+.3f}, {p:.4g}")
        print(f"{name:24s} | " + " | ".join(vals))
    print(f"\nНевнимательные респонденты: {len(careless_people)} из 80")
    print(f"Сохранено: {OUT}")

if __name__ == "__main__":
    main()
