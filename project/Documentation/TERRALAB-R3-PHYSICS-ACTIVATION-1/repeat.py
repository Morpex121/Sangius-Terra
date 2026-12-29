from experiments import *
def repeats():
 for v in compare.variation():
  tag=v['batch']
  yield dict(**v,path='debug PreviewChain',log=' '.join(tag+s+'/game.log' for s in ('','x2','x3')),oracle='printed vector equality only',status='PARTIAL' if v['diff2'] or v['diff3'] else 'PASS_SCOPED')
if __name__=='__main__':table(B/'REPEAT-PREVIEW.csv',repeats())
