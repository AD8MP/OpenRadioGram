import re, json, sys
src, out = sys.argv[1], sys.argv[2]
SOURCE = sys.argv[3] if len(sys.argv) > 3 else 'RRI Affiliated & Non-Affiliated Traffic Nets list, Oct 1 2024'
L = open(src, encoding='utf-8').read().split('\n')
COLS = ['AREA/RGN','STATE','TIME','TZ','DAYS','FREQ','NET','COVERAGE','NOTES','MGR ','MGR EMAIL']
NON_US = {'AB','BC','MB','SK','ON','QC','PQ','NB','NS','PE','NL','NF','LB','YT','NT','NU'}
ZONES = {'Z':'UTC','ET':'Eastern','CT':'Central','MT':'Mountain','PT':'Pacific'}
DAYMAP = {'SU':0,'M':1,'T':2,'W':3,'R':4,'F':5,'S':6}
ACR = set('PACNW EAN CAN WAN IATN TWN TEN ECN MST PST CST EST CDT EDT PDT MDT QSY FISTS KHZ HZ BPSK125 THOR22 I-75 CW SSB NTS ARES RACES VHF UHF ACS ARPSC NC SC NJ NY NYS CT MA RI ME NH VT PA MD DE DC VA WV OH MI IN IL KY WI IA KS MN MO NE ND SD TX OK LA AR MS AL TN GA FL PR VI CA NV HI WA OR ID MT AK AZ NM UT CO WY II III IV KYN VN VSBN VLN NJN NBEMS PSK31 EOC CERT RN PARC IRA OSSBN SET USB LSB FM'.split())
def title(s):
    words = re.split(r'(\s+|/|-|\(|\))', s)
    r = []
    for w in words:
        if w.upper() in ACR or re.fullmatch(r'\d+\w*', w) or re.fullmatch(r'[A-Z]{1,2}\d[A-Z]{1,3}', w): r.append(w.upper())
        elif w.upper() in ('&','AND','OF','THE') and r: r.append(w.lower() if w.upper()!='&' else '&')
        else: r.append(w[:1].upper()+w[1:].lower())
    s = ''.join(r)
    return s[:1].upper()+s[1:]
def sentence(x):
    out = []
    for w in re.split(r'(\s+|,|;|/|&|\.)', x):
        if w.upper() in ACR or re.fullmatch(r'[A-Z]{1,2}\d[A-Z]{1,3}', w) or re.search(r'\d', w): out.append(w)
        else: out.append(w.lower())
    s = ''.join(out)
    return s[:1].upper() + s[1:]
def days(t):
    t = t.strip().upper()
    if not t: return '', ''
    if t == 'DAILY': return 'Daily', ''
    extra = ''
    if 'HOL' in t: extra = 'Holidays too'; t = t.replace('/HOL','')
    if t.startswith('1ST '): return '', 'First ' + {'M':'Monday'}.get(t[4:], t[4:]) + ' of the month'
    s = set()
    for part in re.split(r'[/,]\s*|\s+', t):
        if not part: continue
        m = re.fullmatch(r'(SU|[MTWRFS])-(SU|[MTWRFS])', part)
        if m:
            a, b = DAYMAP[m[1]], DAYMAP[m[2]]
            i = a
            while True:
                s.add(i)
                if i == b: break
                i = (i + 1) % 7
        elif part in DAYMAP: s.add(DAYMAP[part])
        else: extra = (extra + ' ' + part).strip()
    names = ['Sun','Mon','Tue','Wed','Thu','Fri','Sat']
    return ' '.join(names[i] for i in sorted(s)), extra
def mode(freq, name, notes):
    t = (name + ' ' + notes).upper()
    if re.search(r'DIGITAL|PSK|THOR|OLIVIA|NBEMS|PACKET|WINLINK', t): return 'Digital'
    if re.search(r'\bCW\b|SLOW SPEED|TELEGRAPH|FISTS', t): return 'CW'
    m = re.match(r'(\d+\.\d+|\d+)', freq)
    if not m: return 'FM' if 'VHF' in t or 'REPEATER' in t else ''
    f = float(m[1])
    if f >= 50: return 'FM'
    cw = [(1.8,1.84),(3.5,3.6),(7.0,7.125),(10.1,10.15),(14.0,14.15),(18.068,18.11),(21.0,21.2),(28.0,28.3)]
    return 'CW' if any(a <= f < b for a, b in cw) else 'SSB'
rows = []; hdr = None
for l in L:
    if l.lstrip().startswith('AREA/RGN'): hdr = l; continue
    if not hdr or not l.strip() or ('RADIO-RELAY' in l or 'RADIO RELAY' in l) or l.startswith('ALL ADD') or re.match(r'^\w+ -\s', l): continue
    pos = [hdr.index(c) for c in COLS]
    f = [l[pos[i]:(pos[i+1] if i+1 < len(pos) else None)].strip() for i in range(len(pos))]
    area, st, tm, tz, dy, fq, net, cov, notes, mgr = f[:10]
    pre = l[:pos[5]].rstrip()
    pm = re.search(r'(?:^|\s)(\d\d:\d\d|NIGHTS|ALL DAY|DAYS)(?=\s|$)', pre)
    if pm:
        tm = pm[1]; hd = pre[:pm.start()]
        rest = pre[pm.end():].split(None, 1)
        if rest and rest[0] in ZONES or rest and rest[0] == 'NZ': tz = rest[0]; dy = rest[1].strip() if len(rest) > 1 else ''
        else: tz = ''; dy = ' '.join(rest).strip()
    else:
        tm = ''; zm = re.search(r'\s(Z|NZ)\s', pre + ' ')
        hd = pre[:zm.start()] if zm else pre; tz = zm[1] if zm else ''
        dy = pre[zm.end():].strip() if zm else ''
    head = hd.split()
    pm = True
    area = head[0] if head else ''
    st = head[1] if len(head) > 1 else ''
    if area and re.fullmatch(r'[A-Z]{2}(/[A-Z]{2})?', area) and len(head) == 1: area, st = '', area
    if area.startswith(('EU','OC')) or st in ('EU','OC') or tz == 'NZ': continue
    # frequency text that ran into the net name
    m = re.match(r'^(VAR\.\s?VHF/UHF)\s*(.*)$', fq + ' ' + net) if fq.upper().startswith('VAR') else None
    if m: fq, net = 'VHF/UHF (varies)', m[2]
    if re.match(r'E\. KY', fq): notes = (fq + ' ' + notes).strip(); fq = ''
    fq = fq.rstrip('/')
    if '/' in fq and re.match(r'\d+\.\d+/\d', fq): a, b = fq.split('/', 1); fq = a + ' PL ' + b
    t = ''; zone = ZONES.get(tz, '')
    if re.fullmatch(r'\d\d:\d\d', tm): t = tm.replace(':', '')
    elif tm: notes = (tm.title() + '. ' + notes).strip(); zone = ''
    d, extra = days(dy)
    nn = []
    if cov: nn.append(title(cov))
    for x in (extra, notes):
        if x: nn.append(sentence(x))
    mt = mgr.split()
    if len(mt) > 1 and mt[0].isdigit() and nn and re.search(r'\d\.\d+$', nn[-1]): nn[-1] += mt.pop(0)   # notes ran into MGR
    mgr = mt[0] if mt else ''
    if mgr: nn.append('Manager ' + mgr)
    name = title(net)
    ab = ''
    if re.fullmatch(r'[A-Z]{2,4}', net.strip()): name = net.strip(); ab = net.strip()
    m = re.search(r'\(([A-Z0-9]{2,8})\)$', net)
    if m and m[1] not in ('SLOW','EARLY','LATE'): ab = m[1]; name = title(net[:m.start()].strip())
    name = name.replace(' – ', ' - ')
    region = area or 'Independent'
    if region == 'IATN': name = 'IATN ' + name
    rows.append(dict(region=region, state=st, name=name, abbrev=ab, freq=fq, mode=mode(fq, net, notes + ' ' + cov),
                     time=t, zone=zone, days=d, notes='; '.join(n.rstrip('.') for n in nn),
                     source=SOURCE))
json.dump(rows, open(out, 'w'), indent=0)
print(len(rows))
