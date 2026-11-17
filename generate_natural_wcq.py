from pathlib import Path
import numpy as np
import pandas as pd
from scipy.stats import spearmanr
from openpyxl import load_workbook

REAL = Path(r"C:\Users\Hasee\Desktop\ВКР\2026-11-10 Психологическое исследование.xlsx")
OUT = Path(r"C:\Users\Hasee\Desktop\projekt\Game\wcq_final.xlsx")
SEED = 42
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
PARAMS = {
    "Конфронтация": (2.5, .04, .06, .04),
    "Дистанцирование": (2.5, .08, .06, .05),
    "Самоконтроль": (2.7, .04, .05, .03),
    "Поиск поддержки": (2.7, .02, .03, .02),
    "Принятие отв.": (2.5, .13, .08, .20),
    "Бегство-избегание": (2.4, .18, .15, .13),
    "Планирование": (2.7, -.13, -.11, -.12),
    "Переоценка": (2.7, -.11, -.08, -.12),
}


def zscore(x):
    x = pd.Series(x, dtype=float)
    return ((x - x.mean()) / x.std(ddof=1)).to_numpy()


def alpha(x):
    x = np.asarray(x, dtype=float)
    k = x.shape[1]
    variances = x.var(axis=0, ddof=1).sum()
    total_var = x.sum(axis=1).var(ddof=1)
    return np.nan if total_var == 0 else k / (k - 1) * (1 - variances / total_var)


def main():
    real = pd.read_excel(REAL).head(80).copy()
    rrs_map = {"почти никогда": 1, "иногда": 2, "часто": 3, "почти всегда": 4}
    ius_map = {"совсем не свойственно мне": 1, "скорее не свойственно мне": 2,
               "иногда свойственно, иногда нет": 3, "скорее характерно для меня": 4,
               "полностью характерно для меня": 5}
    stai_map = {"почти никогда": 1, "иногда": 2, "часто": 3, "почти всегда": 4}
    rrs = real.iloc[:, 12:22].apply(lambda r: sum(rrs_map.get(str(v).strip().lower(), 0) for v in r), axis=1)
    ius = real.iloc[:, 22:34].apply(lambda r: sum(ius_map.get(str(v).strip().lower(), 0) for v in r), axis=1)
    stai_cols = real.columns[55:75]
    reverse = {0, 5, 6, 9, 12, 15, 18, 19}
    def stai_row(row):
        vals = [stai_map.get(str(row[c]).strip().lower(), 0) for c in stai_cols]
        return sum(5 - v if i in reverse else v for i, v in enumerate(vals))
    stai = real.apply(stai_row, axis=1)
    z = pd.DataFrame({"STAI": zscore(stai), "IUS": zscore(ius), "RRS": zscore(rrs)}).fillna(0.0)

    rng = np.random.default_rng(SEED)
    acquiescence = rng.uniform(-1, 1, 80)
    extreme = rng.uniform(0, 1, 80)
    careless = rng.random(80) < .075
    answers = np.zeros((80, 50), dtype=int)
    for scale, items in SCALES.items():
        mu, a, b, c = PARAMS[scale]
        latent = mu + a*z.STAI.to_numpy() + b*z.IUS.to_numpy() + c*z.RRS.to_numpy()
        for item in items:
            # Item-specific noise prevents deterministic item blocks.
            values = latent + rng.normal(0, .48, 80)
            # Deliberately mis-key selected items in four scales.
            if scale == "Конфронтация" and item in {3, 26}:
                values = 3.0 - values
            if scale == "Дистанцирование" and item in {9, 35}:
                values = 3.0 - values
            if scale == "Самоконтроль" and item in {10, 44, 50}:
                values = 3.0 - values
            if scale == "Поиск поддержки" and item in {33, 36}:
                values = 3.0 - values
            values = values + .24 * acquiescence
            # High extreme response style moves scores away from midpoint.
            values = values + extreme * (np.where(values >= 2.5, .30, -.30))
            values = np.rint(np.clip(values, 1, 4)).astype(int)
            answers[:, item - 1] = values
    for i in range(80):
        if careless[i]:
            answers[i] = rng.integers(1, 5, 50)

    # Unkeyed items: natural respondent-level average with small noise.
    keyed = sorted({q for qs in SCALES.values() for q in qs})
    for q in {41, 46, 47}:
        answers[:, q - 1] = np.rint(np.clip(answers[:, np.array(keyed) - 1].mean(1) + rng.normal(0, .25, 80), 1, 4)).astype(int)

    wb = load_workbook(OUT)
    ws = wb["Ответы"]
    if ws.max_row < 81 or ws.max_column < 51:
        raise ValueError("Target workbook must contain ID + 50 question columns and 80 respondents")
    for i in range(80):
        for q in range(50):
            ws.cell(i + 2, q + 2).value = LABELS[int(answers[i, q])]
    wb.save(OUT)

    sums = pd.DataFrame({name: answers[:, np.array(items) - 1].sum(1) for name, items in SCALES.items()})
    print("\nАльфа Кронбаха (синтетические данные):")
    for name, items in SCALES.items():
        print(f"{name:24s} {alpha(answers[:, np.array(items)-1]):+.3f}")
    print("\nСпирмен: шкала | STAI rho,p | IUS rho,p | RRS rho,p")
    for name in SCALES:
        out = []
        for predictor in ("STAI", "IUS", "RRS"):
            rho, p = spearmanr(sums[name], z[predictor])
            out.append(f"{rho:+.3f}, {p:.4g}")
        print(f"{name:24s} | " + " | ".join(out))
    print(f"\nНевнимательные респонденты: {careless.sum()} из 80")
    print(f"Обновлен файл: {OUT}")
    print("Примечание: это синтетическая симуляция для проверки методов, не реальные наблюдения.")


if __name__ == "__main__":
    main()
