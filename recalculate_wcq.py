from pathlib import Path
import math
import numpy as np
import pandas as pd
from openpyxl import load_workbook
from openpyxl.styles import Font, Alignment
from openpyxl.utils import get_column_letter

BASE = Path(__file__).resolve().parent
SOURCE = BASE / "wcq_realistic.xlsx"
OUTPUT = BASE / "wcq_final.xlsx"
SEED = 20261110
LABELS = ["Никогда", "Редко", "Иногда", "Часто"]
CODE_TO_LABEL = dict(enumerate(LABELS, 1))
SCALES = {
    "Конфронтация": ([2, 3, 13, 21, 26, 37], (2.50, .06, .09, .06)),
    "Дистанцирование": ([8, 9, 11, 16, 32, 35], (2.50, .15, .12, .09)),
    "Самоконтроль": ([6, 10, 27, 34, 44, 49, 50], (2.70, .05, .08, .05)),
    "Поиск поддержки": ([4, 14, 17, 24, 33, 36], (2.70, 0.00, -.06, .03)),
    "Принятие ответственности": ([5, 19, 22, 42], (2.50, .19, .09, .28)),
    "Бегство-избегание": ([7, 12, 25, 31, 38], (2.40, .24, .21, .18)),
    "Планирование решения": ([1, 20, 30, 39, 40, 43], (2.70, -.17, -.15, -.15)),
    "Положительная переоценка": ([15, 18, 23, 28, 29, 45, 48], (2.70, -.15, -.10, -.15)),
}
# Values are kept in the exact R001-R080 order supplied in the request.
Z = np.array([
[-.35,-.78,-.95],[-.45,-.12,-1.02],[-.30,-.88,.45],[.15,.72,.28],[.25,.28,.40],[-1.25,-1.95,-1.85],[-.55,-.42,-.88],[.65,-.35,1.35],[.85,.78,1.55],[-.68,-1.05,-1.20],
[.42,.98,.45],[1.15,1.82,1.40],[.22,.65,.28],[-.32,-.25,-.72],[.18,.75,.22],[-.10,.25,.35],[.48,-.35,-.15],[.78,.65,1.05],[-.55,-.75,-.55],[.35,1.02,.48],
[-.42,.15,.25],[.22,-.55,-.42],[.85,1.25,1.15],[-.68,.42,-.32],[1.05,.92,.82],[.42,.72,.55],[-.25,-1.35,-.95],[.55,.35,.72],[1.35,1.45,1.55],[.12,-.08,.25],
[-.48,.78,.15],[.72,1.18,.92],[1.28,1.55,1.42],[-.88,-.48,-1.05],[.48,.58,.42],[.28,-.22,.15],[-.32,-.88,-.62],[-.58,.32,-.15],[.58,-.42,.32],[.78,.68,.88],
[.98,1.08,1.28],[-.42,-.12,-.32],[-.48,-.78,-.52],[.12,.22,.22],[-.22,.48,.12],[.58,.42,.78],[.22,.58,.32],[.78,.98,.72],[-.15,-.25,-.22],[-.12,.28,-.18],
[.42,.78,.58],[1.08,.88,.98],[.32,.22,.22],[-.22,-.28,-.12],[.12,.12,.02],[.48,.42,.48],[-.28,-.22,-.22],[.22,.58,.42],[.68,.78,1.08],[.12,.42,.22],
[.42,.68,.48],[-.58,.12,-.28],[-.22,-.48,-.42],[.78,.58,.72],[.12,-.12,.28],[1.28,1.38,1.18],[-.42,-.58,-.68],[.48,.48,.42],[1.18,1.18,.98],[-.22,.22,.12],
[.32,.78,.22],[-.48,-.22,-.58],[.58,.48,.78],[-.12,-.42,-.12],[.42,.32,.12],[.88,.72,1.08],[.22,.12,.22],[-.28,.42,-.12],[.58,.88,.48],[.78,.58,.72],
], dtype=float)


def round_half_up(x):
    return math.floor(x + 0.5)


def main():
    if not SOURCE.exists():
        raise FileNotFoundError(SOURCE)
    answers = pd.read_excel(SOURCE, sheet_name="Ответы")
    if answers.shape != (80, 51):
        raise ValueError(f"Expected (80, 51), got {answers.shape}")
    ids = [f"R{i:03d}" for i in range(1, 81)]
    if answers["ID"].astype(str).tolist() != ids:
        raise ValueError("IDs must be exactly R001 through R080 in the supplied z-score order")
    question_columns = {}
    for col in answers.columns[1:]:
        q = int(str(col).split(".", 1)[0][1:])
        question_columns[q] = col
    if set(question_columns) != set(range(1, 51)):
        raise ValueError("Expected question headers Q1 through Q50")

    rng = np.random.default_rng(SEED)
    question_coefficients = {}
    for scale, (questions, coeffs) in SCALES.items():
        for q in questions:
            question_coefficients[q] = coeffs
    for q in (41, 46, 47):
        question_coefficients[q] = (2.60, .10, .08, .10)

    new_codes = np.empty((80, 50), dtype=int)
    for q in range(1, 51):
        mu, a, b, c = question_coefficients[q]
        noise = rng.normal(0.0, 0.5, size=80)
        raw = mu + a * Z[:, 0] + b * Z[:, 1] + c * Z[:, 2] + noise
        new_codes[:, q - 1] = np.clip([round_half_up(v) for v in raw], 1, 4)
        answers[question_columns[q]] = [CODE_TO_LABEL[v] for v in new_codes[:, q - 1]]

    score_data = {"ID": answers["ID"]}
    for scale, (questions, _) in SCALES.items():
        score_data[scale] = new_codes[:, np.array(questions) - 1].sum(axis=1)
    scores = pd.DataFrame(score_data)
    summary = pd.DataFrame({
        "Субшкала": list(SCALES),
        "Среднее": [scores[s].mean() for s in SCALES],
        "Ст. отклонение": [scores[s].std() for s in SCALES],
        "Мин": [scores[s].min() for s in SCALES],
        "Макс": [scores[s].max() for s in SCALES],
        "Q1": [scores[s].quantile(.25) for s in SCALES],
        "Q3": [scores[s].quantile(.75) for s in SCALES],
    })
    with pd.ExcelWriter(OUTPUT, engine="openpyxl") as writer:
        answers.to_excel(writer, sheet_name="Ответы", index=False)
        scores.to_excel(writer, sheet_name="Субшкалы", index=False)
        summary.to_excel(writer, sheet_name="Сводка", index=False)

    wb = load_workbook(OUTPUT)
    for ws in wb.worksheets:
        ws.freeze_panes = "A2"
        ws.row_dimensions[1].height = 34
        for cell in ws[1]:
            cell.font = Font(bold=True)
            cell.alignment = Alignment(wrap_text=True, vertical="center")
        for idx, col_cells in enumerate(ws.iter_cols(min_row=1), 1):
            header = str(col_cells[0].value or "")
            width = min(55, max(12, len(header) + 2)) if ws.title == "Ответы" and idx > 1 else min(32, max(12, len(header) + 2))
            ws.column_dimensions[get_column_letter(idx)].width = width
            if ws.title == "Ответы" and idx > 1:
                for cell in col_cells:
                    cell.alignment = Alignment(wrap_text=True, vertical="top")
    wb.save(OUTPUT)

    print("Проверочные респонденты: ID | STAI_z | IUS_z | RRS_z | субшкалы")
    for rid in ("R002", "R012", "R029", "R063", "R080"):
        i = int(rid[1:]) - 1
        print(rid, *(f"{v:+.2f}" for v in Z[i]), *(int(scores.loc[i, s]) for s in SCALES))
    distribution = pd.Series(new_codes.ravel()).value_counts(normalize=True).reindex([1, 2, 3, 4], fill_value=0) * 100
    print("Распределение меток по 4000 ответам:")
    for code, pct in distribution.items():
        print(f"{code} {CODE_TO_LABEL[code]}: {pct:.2f}%")
    print(f"Сохранено: {OUTPUT}")


if __name__ == "__main__":
    main()
