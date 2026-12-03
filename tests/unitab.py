# Unicode genel kategori aralik tablolari -> src/js/js_regex_tables.h
import unicodedata
cats = {}
for cp in range(0x110000):
    c = unicodedata.category(chr(cp))
    cats.setdefault(c, []).append(cp)
def ranges(cps):
    out = []
    for cp in sorted(cps):
        if out and out[-1][1] + 1 == cp: out[-1][1] = cp
        else: out.append([cp, cp])
    return out
groups = {
 'L': ['Lu','Ll','Lt','Lm','Lo'], 'LC': ['Lu','Ll','Lt'], 'M': ['Mn','Mc','Me'], 'N': ['Nd','Nl','No'],
 'P': ['Pc','Pd','Ps','Pe','Pi','Pf','Po'], 'S': ['Sm','Sc','Sk','So'], 'Z': ['Zs','Zl','Zp'], 'C': ['Cc','Cf','Cs','Co','Cn'],
}
tables = {}
for g, subs in groups.items():
    s = []
    for x in subs: s += cats.get(x, [])
    tables[g] = ranges(s)
for c in cats: tables[c] = ranges(cats[c])
# Alphabetic yaklasik: L + Nl + Mn + Mc
tables['Alphabetic'] = ranges(sum((cats[x] for x in ['Lu','Ll','Lt','Lm','Lo','Nl','Mn','Mc']), []))
names = {
 'L':'Letter','LC':'Cased_Letter','Lu':'Uppercase_Letter','Ll':'Lowercase_Letter','Lt':'Titlecase_Letter','Lm':'Modifier_Letter','Lo':'Other_Letter',
 'M':'Mark','Mn':'Nonspacing_Mark','Mc':'Spacing_Mark','Me':'Enclosing_Mark','N':'Number','Nd':'Decimal_Number','Nl':'Letter_Number','No':'Other_Number',
 'P':'Punctuation','Pc':'Connector_Punctuation','Pd':'Dash_Punctuation','Ps':'Open_Punctuation','Pe':'Close_Punctuation','Pi':'Initial_Punctuation',
 'Pf':'Final_Punctuation','Po':'Other_Punctuation','S':'Symbol','Sm':'Math_Symbol','Sc':'Currency_Symbol','Sk':'Modifier_Symbol','So':'Other_Symbol',
 'Z':'Separator','Zs':'Space_Separator','Zl':'Line_Separator','Zp':'Paragraph_Separator','C':'Other','Cc':'Control','Cf':'Format','Cs':'Surrogate',
 'Co':'Private_Use','Cn':'Unassigned',
}
out = ['// merOS Shield - merRx Unicode tablolari (Unicode %s, build/gen/unitab.py ile uretildi; elle duzenlemeyin)' % unicodedata.unidata_version,
       '#pragma once', '#include <cstdint>', 'namespace mer { namespace js { namespace rx {', 'struct UniTable { const char* name; const char* alias; const uint32_t* r; unsigned n; };']
order = list(names.keys()) + ['Alphabetic']
for k in order:
    rs = tables[k]
    flat = []
    for a, b in rs: flat += [a, b]
    lines = []
    for i in range(0, len(flat), 16): lines.append(','.join('0x%X' % v for v in flat[i:i+16]))
    out.append('static const uint32_t kU_%s[] = {\n%s};' % (k, ',\n'.join(lines)))
out.append('static const UniTable kUniTables[] = {')
for k in order:
    out.append('  {"%s", "%s", kU_%s, %d},' % (k, names.get(k, k), k, len(tables[k])))
out.append('};')
out.append('}}}')
open('/home/claude/w/merOSShield/src/js/js_regex_tables.h', 'w').write('\n'.join(out) + '\n')
print(sum(len(tables[k]) for k in order), 'aralik')
