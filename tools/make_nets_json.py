# Writes download/nets.json, the net list the Nets tab's Check sources button reads:
# python3 tools/make_nets_json.py "<list date / sources line>"
# Takes the nets from consts.json NETS_SEED (build it with parse_rri.py + merge.py first).
import json, sys
d = json.load(open('consts.json', encoding='utf-8'))
out = {'list_date': sys.argv[1] if len(sys.argv) > 1 else '', 'nets': d['NETS_SEED']}
json.dump(out, open('download/nets.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=0)
print(len(out['nets']), 'nets')
