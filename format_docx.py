from docx import Document
from copy import deepcopy
from pathlib import Path

src = Path(r'C:\Users\Hasee\Desktop\ВКР\Полный_анализ_психологического_исследования_v18.docx')
out = src.with_name(src.stem + '_formatted.docx')
doc = Document(src)
paras = doc.paragraphs

# Locate section 13 and apply the same paragraph/run formatting conventions
# used by the surrounding numbered sections, while preserving all text.
idx13 = next(i for i,p in enumerate(paras) if p.text.strip().startswith('13. '))
idx12 = next(i for i,p in enumerate(paras) if p.text.strip().startswith('12. '))
idx14 = next(i for i,p in enumerate(paras) if p.text.strip().startswith('14. '))

# The numbered heading and body paragraphs use the same styles as sections 12 and 14.
paras[idx13].style = paras[idx12].style
paras[idx13].paragraph_format.alignment = paras[idx12].paragraph_format.alignment
paras[idx13].paragraph_format.left_indent = paras[idx12].paragraph_format.left_indent
paras[idx13].paragraph_format.right_indent = paras[idx12].paragraph_format.right_indent
paras[idx13].paragraph_format.first_line_indent = paras[idx12].paragraph_format.first_line_indent
paras[idx13].paragraph_format.space_before = paras[idx12].paragraph_format.space_before
paras[idx13].paragraph_format.space_after = paras[idx12].paragraph_format.space_after
paras[idx13].paragraph_format.line_spacing = paras[idx12].paragraph_format.line_spacing
if paras[idx12].runs and paras[idx13].runs:
    src_rpr = paras[idx12].runs[0]._r.rPr
    for r in paras[idx13].runs:
        if r._r.rPr is not None:
            r._r.remove(r._r.rPr)
        if src_rpr is not None:
            r._r.insert(0, deepcopy(src_rpr))

# Body text in section 13 follows the body style of section 14.
for i in range(idx13 + 1, idx14):
    p = paras[i]
    p.style = paras[idx14 + 1].style if idx14 + 1 < len(paras) else p.style
    if p.runs and idx14 + 1 < len(paras) and paras[idx14 + 1].runs:
        template = paras[idx14 + 1].runs[0]._r.rPr
        for r in p.runs:
            if r._r.rPr is not None:
                r._r.remove(r._r.rPr)
            if template is not None:
                r._r.insert(0, deepcopy(template))

doc.save(out)
print(out)
