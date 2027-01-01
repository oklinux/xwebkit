import re, glob, sys, os
root="/home/ubuntu/xcjs"
def extract(text):
    # Internal well-known Symbol property keys are marked with C octal \\037;
    # normalize them back to the public Symbol.* name for inventory matching.
    text = text.replace("\\037", "")
    names=set(re.findall(r'def_native\([^,]+,\s*"([^"]+)"', text))
    props=set(re.findall(r'obj_set\([^,]+,\s*"([^"]+)"', text))
    ids=set(re.findall(r'case\s+(B_[A-Z0-9_]+)\s*:', text))
    return names, props, ids
base=open(os.path.join(root,"refactor/baseline/xcjs.c.baseline"), encoding="utf-8", errors="replace").read()
bn,bp,bi=extract(base)
cur=open(os.path.join(root,"xcjs.c"), encoding="utf-8", errors="replace").read()
for f in sorted(glob.glob(os.path.join(root,"src/*.inc.c"))):
    cur += "\n" + open(f, encoding="utf-8", errors="replace").read()
cn,cp,ci=extract(cur)
ok=True
for label, old, new in [("def_native",bn,cn),("obj_set",bp,cp),("cases",bi,ci)]:
    lost=sorted(old-new)
    added=sorted(new-old)
    print(f"{label}: baseline={len(old)} current={len(new)} lost={len(lost)} added={len(added)}")
    if lost:
        ok=False
        print("LOST:", ", ".join(lost[:40]))
if not ok:
    sys.exit(1)
print("INVENTORY_OK")
