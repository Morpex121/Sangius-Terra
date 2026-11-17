from pathlib import Path
import numpy as np
import pandas as pd
from openpyxl.styles import Font, Alignment
from openpyxl.utils import get_column_letter

SOURCE = Path(__file__).with_name("wcq_wide.xlsx")
OUTPUT = Path(__file__).with_name("wcq_realistic.xlsx")
SEED = 20261110
LABELS = ["Никогда", "Редко", "Иногда", "Часто"]
REMAP = {"Почти никогда": "Никогда", "Иногда": "Редко", "Часто": "Иногда", "Почти всегда": "Часто"}
CODE = {label: i + 1 for i, label in enumerate(LABELS)}
SCALES = {
    "Конфронтация": [2, 3, 13, 21, 26, 37],
    "Дистанцирование": [8, 9, 11, 16, 32, 35],
    "Самоконтроль": [6, 10, 27, 34, 44, 49, 50],
    "Поиск поддержки": [4, 14, 17, 24, 33, 36],
    "Принятие ответственности": [5, 19, 22, 42],
    "Бегство-избегание": [7, 12, 25, 31, 38],
    "Планирование решения": [1, 20, 30, 39, 40, 43],
    "Положительная переоценка": [15, 18, 23, 28, 29, 45, 48],
}


def main():
    raw = pd.read_excel(SOURCE, sheet_name="WCQ")
    if raw.shape != (80, 51) or raw.columns[0] != "ID":
        raise ValueError(f"Expected 80 respondents and ID + 50 questions; got {raw.shape}")
    columns = {}
    for col in raw.columns[1:]:
        q = int(col.split(".", 1)[0][1:])
        columns[q] = col
    if set(columns) != set(range(1, 51)):
        raise ValueError("Question headers do not contain Q1 through Q50")

    # Rank-preserving per-item calibration: fixed category counts match target rates.
    rng = np.random.default_rng(SEED)
    original = raw.copy()
    original.iloc[:, 1:] = original.iloc[:, 1:].replace(REMAP)
    calibrated = original.copy()
    n = len(raw)
    counts = [6, 18, 34, 22]  # 7.5%, 22.5%, 42.5%, 27.5%
    targets = np.repeat(np.arange(1, 5), counts)
    for q, col in columns.items():
        values = original[col].map(CODE)
        if values.isna().any():
            raise ValueError(f"Unexpected/missing responses in {col}")
        tie_break = rng.random(n)
        order = np.lexsort((tie_break, values.to_numpy()))
        assigned = np.empty(n, dtype=int)
        assigned[order] = targets
        calibrated[col] = [LABELS[v - 1] for v in assigned]

    # A deterministic subset gets a one-step response-style shift on a few items.
    shifted_ids = set(rng.choice(n, size=10, replace=False).tolist())
    for i in shifted_ids:
        direction = 1 if i % 2 else -1
        for q in rng.choice(np.arange(1, 51), size=8, replace=False):
            col = columns[int(q)]
            code = CODE[calibrated.at[i, col]]
            calibrated.at[i, col] = LABELS[min(4, max(1, code + direction)) - 1]

    answers = calibrated.copy()
    score_data = {"ID": raw["ID"]}
    for scale, questions in SCALES.items():
        score_data[scale] = sum(calibrated[columns[q]].map(CODE) for q in questions)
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
        for ws in writer.book.worksheets:
            ws.freeze_panes = "A2"
            ws.row_dimensions[1].height = 32
            for cell in ws[1]:
                cell.font = Font(bold=True)
                cell.alignment = Alignment(wrap_text=True, vertical="center")
            for col_idx, cells in enumerate(ws.iter_cols(min_row=1), 1):
                header = str(cells[0].value or "")
                width = min(55, max(12, len(header) + 2)) if ws.title == "Ответы" and col_idx > 1 else min(32, max(12, len(header) + 2))
                ws.column_dimensions[get_column_letter(col_idx)].width = width
                if ws.title == "Ответы" and col_idx > 1:
                    for cell in cells:
                        cell.alignment = Alignment(wrap_text=True, vertical="top")

    all_answers = answers.iloc[:, 1:].stack()
    percentages = all_answers.value_counts(normalize=True).reindex(LABELS, fill_value=0) * 100
    print(f"Строк: {len(answers)}; листы: Ответы ({len(answers)} строк), Субшкалы ({len(scores)} строк), Сводка ({len(summary)} строк)")
    print("Распределение ответов по 50 пунктам (%):")
    for label, value in percentages.items():
        print(f"{label}: {value:.2f}%")
    print("Средние по субшкалам:")
    for scale in SCALES:
        print(f"{scale}: {scores[scale].mean():.2f}")
    print(f"Сохранено: {OUTPUT}")


if __name__ == "__main__":
    main()
