from pathlib import Path

import pandas as pd
from openpyxl.styles import Alignment
import sys


# Input and output files are in the same directory as this script.
BASE_DIR = Path(__file__).resolve().parent
INPUT_FILE = BASE_DIR / "wcq_long.csv"
OUTPUT_FILE = BASE_DIR / "wcq_wide.xlsx"

ID_COL = "ID"
ITEM_COL = "№ пункта"
QUESTION_COL = "Вопрос (текст)"
ANSWER_COL = "Ответ (0–3)"
ANSWER_LABELS = {
    0: "Почти никогда",
    1: "Иногда",
    2: "Часто",
    3: "Почти всегда",
}


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    # Read the source CSV with Russian column headings.
    df = pd.read_csv(INPUT_FILE, encoding="utf-8-sig")
    required = {ID_COL, ITEM_COL, QUESTION_COL, ANSWER_COL}
    missing = required.difference(df.columns)
    if missing:
        raise ValueError(f"В CSV отсутствуют обязательные столбцы: {sorted(missing)}")

    df[ITEM_COL] = pd.to_numeric(df[ITEM_COL], errors="raise").astype(int)
    df[ANSWER_COL] = pd.to_numeric(df[ANSWER_COL], errors="raise")

    if not df[ANSWER_COL].isin(ANSWER_LABELS).all():
        invalid = sorted(df.loc[~df[ANSWER_COL].isin(ANSWER_LABELS), ANSWER_COL].unique())
        raise ValueError(f"Обнаружены ответы вне диапазона 0–3: {invalid}")
    if df.duplicated([ID_COL, ITEM_COL]).any():
        raise ValueError("Есть повторяющиеся пары «ID — № пункта»; pivot не может их однозначно преобразовать.")

    # Ensure the column order follows question numbers 1–50.
    item_numbers = sorted(df[ITEM_COL].unique())
    if item_numbers != list(range(1, 51)):
        raise ValueError(f"Ожидались номера вопросов 1–50; найдены: {item_numbers}")

    question_text = (
        df[[ITEM_COL, QUESTION_COL]]
        .drop_duplicates(subset=ITEM_COL)
        .set_index(ITEM_COL)[QUESTION_COL]
    )
    if df.groupby(ITEM_COL)[QUESTION_COL].nunique().gt(1).any():
        raise ValueError("Для одного номера вопроса в CSV указаны разные тексты.")
    headers = {
        number: f"Q{number}. {question_text.loc[number]}"
        for number in item_numbers
    }

    wide = df.pivot(index=ID_COL, columns=ITEM_COL, values=ANSWER_COL)
    wide = wide.reindex(columns=item_numbers)
    wide = wide.rename(columns=headers)
    wide.index.name = ID_COL
    wide = wide.replace(ANSWER_LABELS)

    # Write a readable Excel workbook with frozen ID/header and wrapped question headings.
    with pd.ExcelWriter(OUTPUT_FILE, engine="openpyxl") as writer:
        wide.to_excel(writer, sheet_name="WCQ")
        worksheet = writer.sheets["WCQ"]
        worksheet.freeze_panes = "B2"
        worksheet.auto_filter.ref = worksheet.dimensions
        worksheet.column_dimensions["A"].width = 12
        for column in worksheet.iter_cols(min_col=2, max_col=worksheet.max_column):
            letter = column[0].column_letter
            worksheet.column_dimensions[letter].width = 34
            column[0].alignment = Alignment(wrap_text=True, vertical="top")

    print(f"Готово: {OUTPUT_FILE}")
    print(f"Строк: {len(wide)}; вопросов: {len(wide.columns)}")


if __name__ == "__main__":
    main()
