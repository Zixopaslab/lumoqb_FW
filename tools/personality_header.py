Import("env")
import json
from pathlib import Path

root=Path(env.subst("$PROJECT_DIR"))
profile=json.loads((root/"personality.json").read_text(encoding="utf-8"))
name=profile.get("assistantName")
if not isinstance(name,str) or not name.strip() or len(name)>24 or any(ord(c)<32 or ord(c)>126 for c in name):
    raise ValueError("assistantName must be 1-24 printable ASCII characters for the display font")
folder=root/".pio/generated"
folder.mkdir(parents=True,exist_ok=True)
header=folder/"PersonalityName.h"
text="#pragma once\nstatic constexpr char AI_ASSISTANT_NAME[]="+json.dumps(name)+";\n"
if not header.exists() or header.read_text()!=text:
    header.write_text(text,encoding="utf-8")
env.Append(CPPPATH=[str(folder)])
