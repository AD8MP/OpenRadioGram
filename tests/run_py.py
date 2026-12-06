import sys, json, hashlib, tempfile, os, datetime
sys.path.insert(0, "/home/user/tools/pyrun")
import openradiogram as o
cases = json.load(open(sys.argv[1]))
out = []
def norm(v):
    if isinstance(v, tuple): return [norm(x) for x in v]
    if isinstance(v, list): return [norm(x) for x in v]
    return v
for fn, args in cases:
    try:
        if fn == "spell_punct": r = list(o.spell_punct(*args))
        elif fn == "spell_at_cursor": r = list(o.spell_at_cursor(*args))
        elif fn == "ics_date":
            r = o.ics_date(args[0], year=args[1])
        elif fn == "split_city_zip": r = list(o.split_city_zip(*args))
        elif fn == "crc_of": r = o.Database.crc_of(args[0])
        elif fn == "ics_crc_of": r = o.Database.ics_crc_of(args[0])
        elif fn in ("pdf_radiogram", "pdf_ics213"):
            pdf = (o.build_radiogram_pdf if fn == "pdf_radiogram" else o.build_ics213_pdf)(args[0])
            p = tempfile.mktemp(suffix=".pdf"); pdf.save(p); r = hashlib.md5(open(p, "rb").read()).hexdigest(); os.remove(p)
        elif fn == "delivery_status":
            now = datetime.datetime.fromisoformat(args[2]).replace(tzinfo=datetime.timezone.utc)
            r = list(o.delivery_status(args[0], args[1], now))
        elif fn == "ics_radiogram_lines": r = o.ics_radiogram(args[0], args[1])[1][1:]
        elif fn == "ics_fields": r = [list(x) for x in o.ics_fields(args[0])]
        elif fn == "ics_ref": r = o._ics_ref(args[0])
        elif fn == "sort_order":
            col, vals = args
            r = sorted(vals, key=lambda v: o.sort_value(col, v))
        elif fn == "hx_box_pairs" or fn == "hx_pairs": r = [list(x) for x in getattr(o, fn)(*args)]
        else: r = getattr(o, fn)(*args)
        out.append(norm(r))
    except Exception as e:
        out.append("EXC " + type(e).__name__ + " " + str(e))
json.dump(out, open(sys.argv[2], "w"), indent=0, ensure_ascii=False)
