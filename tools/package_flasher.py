#!/usr/bin/env python3
"""Maintainer tool: package a credential-free build as a source-free flash kit."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import zipfile
from flash_cube import OFFSETS,load_bundle,read_configuration

def main():
    root=Path(__file__).resolve().parent.parent
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build-dir',type=Path,required=True)
    p.add_argument('--boot-app0',type=Path,required=True)
    p.add_argument('--output',type=Path,default=root/'firmware/ai_assistance')
    p.add_argument('--version',default='1.1.0')
    args=p.parse_args();out=args.output;out.mkdir(parents=True,exist_ok=True)
    cfg=read_configuration((args.build_dir/'firmware.bin').read_bytes())
    if cfg['ssid']!='YOUR_WIFI_NAME' or cfg['password']!='YOUR_WIFI_PASSWORD' or cfg['backend']!='https://ai.example.com' or cfg['deviceToken']:
        raise ValueError('Refusing to publish a configured firmware image. Build without include/local_config.h.')
    entries=[]
    for name,offset in OFFSETS.items():
        source=args.boot_app0 if name=='boot_app0.bin' else args.build_dir/name
        data=source.read_bytes();(out/name).write_bytes(data)
        entries.append({'name':name,'offset':hex(offset),'size':len(data),'sha256':hashlib.sha256(data).hexdigest()})
    manifest={'format':1,'project':'lumoqb-ai-assistance','version':args.version,'chip':'esp32','flashSize':'16MB','configuration':'LUMOQB_AI_USER_CONFIG_V1','files':entries}
    (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n',encoding='utf-8')
    load_bundle(out)
    kit=root/'dist/lumoqb-ai-flash-kit.zip';kit.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(kit,'w',zipfile.ZIP_DEFLATED) as z:
        z.write(root/'tools/flash_cube.py','flash_cube.py')
        z.write(root/'tools/flash-requirements.txt','flash-requirements.txt')
        z.write(root/'docs/FLASH_WITH_PYTHON.md','README.md')
        for name in list(OFFSETS)+['manifest.json']:z.write(out/name,'firmware/ai_assistance/'+name)
    # Distribute this ZIP alongside the images so users need not download C++.
    shutil.copy2(kit,out/'lumoqb-ai-flash-kit.zip')
    print('Packaged credential-free images and '+str(kit))

if __name__=='__main__':main()
