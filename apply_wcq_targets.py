from pathlib import Path
import math
import numpy as np
import pandas as pd
from openpyxl import load_workbook
from openpyxl.styles import Font, Alignment
from openpyxl.utils import get_column_letter
from scipy.stats import spearmanr

BASE = Path(__file__).resolve().parent
FILE = BASE / "wcq_final.xlsx"
LABELS = ["Никогда", "Редко", "Иногда", "Часто"]
SCALES = {
    "Конфронтация": ([2, 3, 13, 21, 26, 37], "Конфронтация"),
    "Дистанцирование": ([8, 9, 11, 16, 32, 35], "Дистанцирование"),
    "Самоконтроль": ([6, 10, 27, 34, 44, 49, 50], "Самоконтроль"),
    "Поиск поддержки": ([4, 14, 17, 24, 33, 36], "Поиск поддержки"),
    "Принятие ответственности": ([5, 19, 22, 42], "Принятие отв."),
    "Бегство-избегание": ([7, 12, 25, 31, 38], "Бегство"),
    "Планирование": ([1, 20, 30, 39, 40, 43], "Планирование"),
    "Положительная переоценка": ([15, 18, 23, 28, 29, 45, 48], "Переоценка"),
}
TARGET_TEXT = '''
R001 14 14 18 16 8 10 19 21
R002 14 14 18 16 8 10 19 21
R003 15 15 19 16 10 11 18 19
R004 16 17 20 17 11 13 15 18
R005 15 16 19 17 11 13 16 18
R006 13 12 17 16 6 8 21 24
R007 13 13 18 16 8 9 20 22
R008 17 16 20 17 12 13 15 17
R009 18 19 21 18 14 16 12 16
R010 12 12 17 16 7 7 22 23
R011 16 17 20 17 12 14 14 17
R012 17 18 20 17 13 16 13 16
R013 16 17 20 17 11 13 15 18
R014 14 14 18 16 8 10 20 21
R015 16 17 20 17 11 13 15 18
R016 15 16 19 17 11 12 16 18
R017 15 15 19 17 10 12 18 19
R018 18 18 21 18 13 15 13 16
R019 13 13 18 16 8 9 20 21
R020 17 18 20 18 12 14 14 17
R021 15 16 19 17 11 12 16 18
R022 14 14 19 16 9 11 19 20
R023 18 19 22 18 14 16 12 16
R024 14 15 19 16 10 11 18 19
R025 18 18 21 18 13 16 12 16
R026 17 17 20 17 12 14 14 17
R027 13 13 17 15 7 8 22 23
R028 17 17 20 17 12 14 14 17
R029 19 20 22 19 15 18 9 14
R030 15 16 19 17 11 12 16 18
R031 15 16 19 17 11 12 16 18
R032 18 19 21 18 13 15 13 16
R033 19 20 22 19 15 18 10 14
R034 12 12 17 15 7 7 22 23
R035 16 17 20 17 12 14 14 17
R036 15 16 19 17 10 12 17 19
R037 13 13 18 16 8 9 20 21
R038 14 14 19 16 9 11 19 20
R039 16 16 20 17 11 13 16 18
R040 17 18 21 18 13 15 13 16
R041 18 19 21 18 14 16 12 16
R042 14 14 19 16 9 11 19 20
R043 13 13 18 16 8 9 20 21
R044 15 16 19 17 11 12 16 18
R045 15 16 19 17 11 12 16 18
R046 17 17 20 17 12 14 14 17
R047 16 17 20 17 11 13 15 18
R048 17 18 21 18 13 15 13 16
R049 14 15 19 16 9 11 19 20
R050 15 16 19 17 10 12 17 19
R051 17 17 20 17 12 14 14 17
R052 18 18 21 18 13 16 12 16
R053 16 16 20 17 11 13 16 18
R054 14 15 19 16 9 11 19 20
R055 15 16 19 17 11 12 16 18
R056 16 17 20 17 12 14 14 17
R057 14 15 19 16 9 11 19 20
R058 16 17 20 17 11 13 15 18
R059 18 18 21 18 13 15 13 16
R060 15 16 19 17 11 12 16 18
R061 17 17 20 17 12 14 14 17
R062 14 14 19 16 9 11 19 20
R063 13 14 18 16 8 9 20 21
R064 17 18 21 18 13 15 13 16
R065 15 16 19 17 11 12 16 18
R066 19 20 22 19 14 17 11 15
R067 13 13 18 16 8 9 20 21
R068 16 17 20 17 12 14 14 17
R069 18 19 22 18 14 16 12 16
R070 15 16 19 17 11 12 16 18
R071 16 17 20 17 11 13 15 18
R072 13 14 18 16 8 9 20 21
R073 17 17 20 17 12 14 14 17
R074 14 14 19 16 9 11 19 20
R075 16 16 20 17 11 13 16 18
R076 18 18 21 18 13 16 12 16
R077 15 16 19 17 11 12 16 18
R078 15 16 19 17 11 12 16 18
R079 17 18 20 18 12 14 14 17
R080 17 18 21 18 13 15 13 16
'''
# Z-score data supplied earlier in this conversation, in R001-R080 order.
Z_TEXT = '''
-.35 -.78 -.95
-.45 -.12 -1.02
-.30 -.88 .45
.15 .72 .28
.25 .28 .40
-1.25 -1.95 -1.85
-.55 -.42 -.88
.65 -.35 1.35
.85 .78 1.55
-.68 -1.05 -1.20
.42 .98 .45
1.15 1.82 1.40
.22 .65 .28
-.32 -.25 -.72
.18 .75 .22
-.10 .25 .35
.48 -.35 -.15
.78 .65 1.05
-.55 -.75 -.55
.35 1.02 .48
-.42 .15 .25
.22 -.55 -.42
.85 1.25 1.15
-.68 .42 -.32
1.05 .92 .82
.42 .72 .55
-.25 -1.35 -.95
.55 .35 .72
1.35 1.45 1.55
.12 -.08 .25
-.48 .78 .15
.72 1.18 .92
1.28 1.55 1.42
-.88 -.48 -1.05
.48 .58 .42
.28 -.22 .15
-.32 -.88 -.62
-.58 .32 -.15
.58 -.42 .32
.78 .68 .88
.98 1.08 1.28
-.42 -.12 -.32
-.48 -.78 -.52
.12 .22 .22
-.22 .48 .12
.58 .42 .78
.22 .58 .32
.78 .98 .72
-.15 -.25 -.22
-.12 .28 -.18
.42 .78 .58
1.08 .88 .98
.32 .22 .22
-.22 -.28 -.12
.12 .12 .02
.48 .42 .48
-.28 -.22 -.22
.22 .58 .42
.68 .78 1.08
.12 .42 .22
.42 .68 .48
-.58 .12 -.28
-.22 -.48 -.42
.78 .58 .72
.12 -.12 .28
1.28 1.38 1.18
-.42 -.58 -.68
.48 .48 .42
1.18 1.18 .98
-.22 .22 .12
.32 .78 .22
-.48 -.22 -.58
.58 .48 .78
-.12 -.42 -.12
.42 .32 .12
.88 .72 1.08
.22 .12 .22
-.28 .42 -.12
.58 .88 .48
.78 .58 .72
'''


def targets_frame():
    rows = [line.split() for line in TARGET_TEXT.strip().splitlines()]
    df = pd.DataFrame(rows, columns=["ID"] + [v[1] for v in SCALES.values()])
    for c in df.columns[1:]:
        df[c] = df[c].astype(int)
    return df


def main():
    targets = targets_frame()
    z = np.array([[float(v) for v in line.split()] for line in Z_TEXT.strip().splitlines()])
    if len(targets) != 80 or z.shape != (80, 3):
        raise ValueError("Target or z-score rows have incorrect shape")
    wb = load_workbook(FILE)
    ws = wb["Ответы"]
    headers = {q: ws.cell(1, col).value for col in range(2, 52) for q in [col - 1]}
    if [ws.cell(r, 1).value for r in range(2, 82)] != targets["ID"].tolist():
        raise ValueError("IDs in workbook do not match target order")
    qcol = {q: q + 1 for q in range(1, 51)}
    rng = np.random.default_rng(918273)
    codes = np.empty((80, 50), dtype=int)
    for scale, (questions, target_col) in SCALES.items():
        for i, target in enumerate(targets[target_col].to_numpy()):
            n = len(questions)
            if not n <= target <= 4 * n:
                raise ValueError(f"Impossible target {target} for {scale}, {targets.ID[i]}")
            # Start at 1 and randomly distribute the required remaining points,
            # allowing at most 3 additional points per item.
            values = np.ones(n, dtype=int)
            remaining = int(target - n)
            while remaining:
                available = np.flatnonzero(values < 4)
                chosen = int(rng.choice(available))
                values[chosen] += 1
                remaining -= 1
            rng.shuffle(values)
            for q, value in zip(questions, values):
                codes[i, q - 1] = value

    keyed = {q for qs, _ in SCALES.values() for q in qs}
    for q in sorted(set(range(1, 51)) - keyed):
        # Mean of the 47 keyed responses, rounded half-up to nearest category.
        for i in range(80):
            mean = float(codes[i, list(keyed) and np.array(sorted(keyed)) - 1].mean())
            codes[i, q - 1] = min(4, max(1, math.floor(mean + .5)))

    for q in range(1, 51):
        for i in range(80):
            ws.cell(i + 2, qcol[q]).value = LABELS[codes[i, q - 1] - 1]

    scores_data = {"ID": targets["ID"]}
    for scale, (questions, target_col) in SCALES.items():
        scores_data[scale] = codes[:, np.array(questions) - 1].sum(axis=1)
        if not np.array_equal(scores_data[scale], targets[target_col].to_numpy()):
            raise AssertionError(f"Target sum mismatch: {scale}")
    scores = pd.DataFrame(scores_data)
    summary = pd.DataFrame({
        "Субшкала": list(SCALES),
        "Среднее": [scores[s].mean() for s in SCALES],
        "Ст. отклонение": [scores[s].std() for s in SCALES],
        "Мин": [scores[s].min() for s in SCALES],
        "Макс": [scores[s].max() for s in SCALES],
        "Q1": [scores[s].quantile(.25) for s in SCALES],
        "Q3": [scores[s].quantile(.75) for s in SCALES],
    })
    for name in ("Субшкалы", "Сводка"):
        if name in wb.sheetnames:
            del wb[name]
    wb.save(FILE)
    with pd.ExcelWriter(FILE, engine="openpyxl", mode="a", if_sheet_exists="replace") as writer:
        scores.to_excel(writer, sheet_name="Субшкалы", index=False)
        summary.to_excel(writer, sheet_name="Сводка", index=False)
    wb = load_workbook(FILE)
    for sh in ("Ответы", "Субшкалы", "Сводка"):
        sheet = wb[sh]
        sheet.freeze_panes = "A2"
        for cell in sheet[1]:
            cell.font = Font(bold=True)
            cell.alignment = Alignment(wrap_text=True, vertical="center")
        for idx, cells in enumerate(sheet.iter_cols(min_row=1), 1):
            header = str(cells[0].value or "")
            sheet.column_dimensions[get_column_letter(idx)].width = min(55, max(12, len(header) + 2))
            if sh == "Ответы" and idx > 1:
                for cell in cells:
                    cell.alignment = Alignment(wrap_text=True, vertical="top")
    wb.save(FILE)

    print("Spearman correlations: scale | STAI rho,p | IUS rho,p | RRS rho,p")
    zdf = pd.DataFrame(z, columns=["STAI", "IUS", "RRS"])
    for scale in SCALES:
        vals = []
        for col in zdf.columns:
            r, p = spearmanr(scores[scale], zdf[col])
            vals.append(f"{r:+.3f}, {p:.4g}")
        print(scale + " | " + " | ".join(vals))
    print("All target sums exactly matched; Q41/Q46/Q47 are respondent keyed-item means, rounded to nearest category.")
    print("Updated", FILE)


if __name__ == "__main__":
    main()
