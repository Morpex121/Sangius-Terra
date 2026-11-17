import csv, random
from pathlib import Path

# Explicitly synthetic teaching data; each 50-item block is assigned to one
# illustrative coping dimension for summation. Not an official scoring key.
rng = random.Random(20261110)
blocks = [7,6,6,6,6,7,6,6]
columns = ['ID','note'] + [f'item_{i:02d}' for i in range(1,51)] + [
    'confrontive','distancing','self_controlling','social_support',
    'accepting_responsibility','escape_avoidance','planful_problem_solving','positive_reappraisal']
rows=[]
for r in range(1,81):
    # Person-specific coping tendencies create correlated, non-uniform response patterns.
    traits=[max(0.35,min(2.65,rng.gauss(1.45,0.48))) for _ in range(8)]
    answers=[]
    scores=[]
    for n,trait in zip(blocks,traits):
        vals=[]
        for _ in range(n):
            v=max(0,min(3,round(trait+rng.gauss(0,0.72))))
            vals.append(v)
        answers.extend(vals)
        scores.append(sum(vals))
    rows.append([f'R{r:03d}','SYNTHETIC_DEMO_DATA']+answers+scores)
out=Path(__file__).with_name('wcq_synthetic_demo.csv')
with out.open('w',newline='',encoding='utf-8-sig') as f:
    w=csv.writer(f); w.writerow(columns); w.writerows(rows)
print(f'{out.resolve()} ({len(rows)} rows, {len(columns)} columns)')
