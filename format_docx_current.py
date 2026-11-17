from docx import Document
from copy import deepcopy
from pathlib import Path

src = Path(r'C:\Users\Hasee\Desktop\ВКР\Полный_анализ_психологического_исследования_v18.docx')
out = src.with_name(src.stem + '_formatted.docx')
doc = Document(src)
paras = doc.paragraphs
idx13 = next(i for i,p in enumerate(paras) if p.text.strip().startswith('13. '))
idx14 = next(i for i,p in enumerate(paras) if p.text.strip().startswith('14. '))

# Match the numbered heading to the following section heading.
paras[idx13].style = paras[idx14].style
paras[idx13].paragraph_format.alignment = paras[idx14].paragraph_format.alignment
paras[idx13].paragraph_format.left_indent = paras[idx14].paragraph_format.left_indent
paras[idx13].paragraph_format.right_indent = paras[idx14].paragraph_format.right_indent
paras[idx13].paragraph_format.first_line_indent = paras[idx14].paragraph_format.first_line_indent
paras[idx13].paragraph_format.space_before = paras[idx14].paragraph_format.space_before
paras[idx13].paragraph_format.space_after = paras[idx14].paragraph_format.space_after
paras[idx13].paragraph_format.line_spacing = paras[idx14].paragraph_format.line_spacing
if paras[idx14].runs and paras[idx13].runs:
    template = paras[idx14].runs[0]._r.rPr
    for r in paras[idx13].runs:
        if r._r.rPr is not None:
            r._r.remove(r._r.rPr)
        if template is not None:
            r._r.insert(0, deepcopy(template))

doc.save(out)
print('saved')
