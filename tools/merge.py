import json, sys
rri = json.load(open(sys.argv[1])); out = sys.argv[2]
# optional: argv[3] = an older seed file, so note-only nets keep their seed numbers;
#           argv[4] = extra nets (JSON list) from other sources
old = json.load(open(sys.argv[3])) if len(sys.argv) > 3 else []
extras = json.load(open(sys.argv[4])) if len(sys.argv) > 4 else []
# region names: NTS region number first, then its area
RENAME = {'EAN/1RN':'1RN / EAN','EAN/2RN':'2RN / EAN','EAN/3RN':'3RN / EAN','EAN/4RN':'4RN / EAN',
          'CAN/5RN':'5RN / CAN','WAN/6RN':'6RN / WAN','WAN/7RN':'7RN / WAN','EAN/8RN':'8RN / EAN',
          'CAN/9RN':'9RN / CAN','CAN/TEN':'10RN / CAN','EAN/ECN':'11RN / EAN','ECN':'11RN / EAN',
          'WAN/TWN':'12RN / WAN'}
OFF = {'UTC':0,'Eastern':-5,'Central':-6,'Mountain':-7,'Pacific':-8}
SRC = 'Your note "Traffic Nets Found"'
def utc(t, z):
    if not t or z not in OFF: return None
    return (int(t[:2])*60 + int(t[2:]) - OFF[z]*60) % 1440
def f3(f):
    try: return round(float(f.split()[0].split('/')[0]), 3)
    except: return None
# region, state, name, abbrev, freq, mode, time(ET), days, notes ; STATUS below from the note's C / NH marks
note = [
 ('EAN/8RN','OH','Ohio Single Sideband Net','OSSBN','3.9725','SSB','1030','Daily','Session 1'),
 ('EAN/8RN','WV','West Virginia Midday Net','','7.235','SSB','1045','Daily','Or 3.805'),
 ('EAN/8RN','MI','Michigan Amateur Communications System','MACS','7.232','SSB','1100','',''),
 ('EAN','','Eastern Area Net','EAN','7.222','SSB','1330','Daily',''),
 ('EAN/8RN','','8 Region Traffic Net SSB','8RN','7.285','SSB','1345','',''),
 ('EAN/8RN','','8th Region Net - Early','8RN','7.235','SSB','1245','Daily',''),
 ('EAN/8RN','','8th Region Net - Late','8RN','7.235','SSB','1430','Daily',''),
 ('EAN/8RN','','Eighth Region Net','8RN','7.235','SSB','1530','',''),
 ('EAN/8RN','OH','Ohio Single Sideband Net','OSSBN','3.9725','SSB','1615','','Session 2'),
 ('EAN/8RN','','Eighth Region Net','8RN','3.865','SSB','1630','','Late net'),
 ('EAN/8RN','MI','Upper Peninsula Net','UPN','3.920','SSB','1700','',''),
 ('EAN/8RN','WV','West Virginia Fone Net','WVFN','3.810','SSB','1800','','80 m; wvarrl.com/nts'),
 ('EAN/8RN','OH','Ohio Single Sideband Net','OSSBN','3.9725','SSB','1810','','Session 3 (the RRI list has 18:45)'),
 ('EAN/8RN','WV','West Virginia CW Net - Early','','3.567','CW','1900','Daily',''),
 ('EAN/8RN','MI','Michigan Traffic Net','MTN','3.952','SSB','1900','',''),
 ('CAN/5RN','LA','Louisiana Traffic Net','','3.910','SSB','1900','',''),
 ('EAN/8RN','MI','Great Lakes Emergency & Traffic Net','GLETN','3.9325','SSB','2000','',''),
 ('EAN/8RN','MI','Southeastern Michigan Traffic Net','SEMTN','146.760 PL 100.0','FM','2215','',''),
]
STATUS = {('3.9725','1615'):'Confirmed', ('3.810','1800'):'Confirmed', ('3.910','1900'):'Confirmed',
          ('146.760 PL 100.0','2215'):'Confirmed', ('3.952','1900'):'Not heard'}
for r in rri: r['status'] = ''
for reg, st, name, ab, fq, md, t, d, nt in note:
    stt = STATUS.get((fq, t), '')
    u = utc(t, 'Eastern'); hit = None
    for r in rri:
        fr = f3(r['freq']); fn = f3(fq)
        if fr and fn and abs(fr - fn) < 0.0015 and utc(r['time'], r['zone']) == u: hit = r; break
    if hit is None and 'Session 3' in nt:
        hit = next((r for r in rri if r['state']=='OH' and r['time']=='1845' and r['freq']=='3.9725'), None)
    if hit:
        if ab and not hit['abbrev']: hit['abbrev'] = ab
        if stt: hit['status'] = stt
        if fq.startswith('146.760') and 'PL' not in hit['freq']: hit['freq'] = fq
        extra = 'Also in your note "Traffic Nets Found"' + (' (' + nt + ')' if nt else '')
        hit['notes'] = '; '.join(x for x in (hit['notes'], extra) if x)
    else:
        rri.append(dict(region=reg, state=st, name=name, abbrev=ab, freq=fq, mode=md, time=t, zone='Eastern',
                        days=d, notes=nt, source=SRC, status=stt))
n_rri = len(rri) - sum(1 for r in rri if r['source'] == SRC)
for i, r in enumerate(rri[:n_rri]): r['seed'] = (1001 if old else 1) + i
nxt = 3001
for r in rri[n_rri:]:
    o = next((x for x in old if x['source'] == SRC and x['name'] == r['name'] and x['time'] == r['time']), None)
    if o: r['seed'] = o['seed']
    else: r['seed'] = nxt; nxt += 1
for i, r in enumerate(extras):
    r.setdefault('status', ''); r.setdefault('abbrev', ''); r['seed'] = 2001 + i
    rri.append(r)
for r in rri: r['region'] = RENAME.get(r['region'], r['region'])
json.dump(rri, open(out, 'w'), ensure_ascii=False, indent=0)
print(len(rri), sum(1 for r in rri if r['source']==SRC))
