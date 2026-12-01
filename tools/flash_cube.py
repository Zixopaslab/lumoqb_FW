#!/usr/bin/env python3
"""Flash a prebuilt AI-only LumoQB image. Python 3.9+; no C++ or PlatformIO."""
import argparse
import getpass
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

MAGIC=b"LUMOQB_AI_USER_CONFIG_V1".ljust(32,b"\0")
FIELDS=(('ssid',33),('password',65),('backend',128),('deviceToken',129),('assistantName',25))
CONFIG_SIZE=32+sum(size for _,size in FIELDS)
OFFSETS={'bootloader.bin':0x1000,'partitions.bin':0x8000,'boot_app0.bin':0xe000,'firmware.bin':0x10000}
LIMITS={'bootloader.bin':0x7000,'partitions.bin':0x1000,'boot_app0.bin':0x2000,'firmware.bin':0x600000}

def image_layout(data):
    """Validate an unsigned ESP32 image's segments, XOR checksum and SHA-256."""
    if len(data)<24 or data[0]!=0xe9 or not 1<=data[1]<=16:
        raise ValueError('Not a supported ESP32 application image.')
    if struct.unpack_from('<H',data,12)[0]!=0 or data[23]!=1:
        raise ValueError('Expected an original ESP32 image with an appended SHA-256 digest.')
    segments=[];position=24;checksum=0xef
    for _ in range(data[1]):
        if position+8>len(data):raise ValueError('Truncated segment header.')
        _,size=struct.unpack_from('<II',data,position);position+=8
        if position+size>len(data):raise ValueError('Truncated image segment.')
        segments.append((position,position+size))
        for value in data[position:position+size]:checksum^=value
        position+=size
    checksum_at=position|15;digest_at=checksum_at+1
    if len(data)!=digest_at+32:
        raise ValueError('Unsupported image length; signed/encrypted/padded images cannot be personalized.')
    if data[checksum_at]!=checksum or hashlib.sha256(data[:digest_at]).digest()!=data[digest_at:]:
        raise ValueError('Application image checksum or digest is invalid.')
    return segments,checksum_at,digest_at

def config_location(data,segments):
    at=data.find(MAGIC)
    if at<0 or data.find(MAGIC,at+1)>=0 or not any(start<=at and at+CONFIG_SIZE<=end for start,end in segments):
        raise ValueError('Missing, duplicated or unsupported AI configuration block.')
    return at

def read_configuration(data):
    segments,_,_=image_layout(data);at=config_location(data,segments)+32;result={}
    for name,size in FIELDS:
        field=data[at:at+size]
        if b'\0' not in field:raise ValueError('Invalid configuration field.')
        result[name]=field.split(b'\0',1)[0].decode('utf-8');at+=size
    return result

def validate_configuration(cfg):
    if not cfg['ssid'] or cfg['ssid']=='YOUR_WIFI_NAME':raise ValueError('Enter your Wi-Fi SSID.')
    for name,size in FIELDS:
        value=cfg[name]
        if not isinstance(value,str) or '\0' in value or len(value.encode('utf-8'))>=size:
            raise ValueError('Configuration field is too long or invalid: '+name)
    password=cfg['password'];length=len(password.encode('utf-8'))
    if length and (length<8 or length==64 and not re.fullmatch('[a-fA-F0-9]{64}',password)):
        raise ValueError('Wi-Fi password must be 8-63 bytes, 64 hexadecimal digits, or empty for an open network.')
    url=urlsplit(cfg['backend'])
    if (url.scheme!='https' or not url.hostname or url.username or url.password or url.port is not None
        or url.path or url.query or url.fragment or url.hostname=='ai.example.com'
        or not re.fullmatch(r'[A-Za-z0-9.-]+',url.netloc) or url.hostname=='api.openai.com'):
        raise ValueError('Backend must be your HTTPS hostname only, e.g. https://ai.your-domain.com (no slash or port).')
    if not re.fullmatch('[A-Za-z0-9_-]{32,128}',cfg['deviceToken']) or cfg['deviceToken'].startswith('sk-'):
        raise ValueError('Use your backend device token (32-128 characters), never an OpenAI API key.')
    if not 1<=len(cfg['assistantName'])<=24 or any(not 32<=ord(c)<=126 for c in cfg['assistantName']):
        raise ValueError('Assistant name must be 1-24 printable ASCII characters.')

def personalize(data,cfg):
    validate_configuration(cfg)
    segments,checksum_at,digest_at=image_layout(data);at=config_location(data,segments)+32
    patched=bytearray(data)
    for name,size in FIELDS:
        value=cfg[name].encode('utf-8');patched[at:at+size]=value.ljust(size,b'\0');at+=size
    checksum=0xef
    for start,end in segments:
        for value in patched[start:end]:checksum^=value
    patched[checksum_at]=checksum;patched[digest_at:]=hashlib.sha256(patched[:digest_at]).digest()
    image_layout(patched)
    return bytes(patched)

def default_bundle():
    here=Path(__file__).resolve().parent
    for path in (here/'firmware/ai_assistance',here.parent/'firmware/ai_assistance'):
        if (path/'manifest.json').is_file():return path
    return here.parent/'firmware/ai_assistance'

def load_bundle(folder):
    folder=Path(folder).resolve();manifest=json.loads((folder/'manifest.json').read_text(encoding='utf-8'))
    if not isinstance(manifest,dict) or manifest.get('format')!=1 or manifest.get('chip')!='esp32' or manifest.get('flashSize')!='16MB':
        raise ValueError('Unsupported firmware manifest.')
    entries=manifest.get('files',[])
    if not isinstance(entries,list) or len(entries)!=4 or not all(isinstance(e,dict) for e in entries) or {e.get('name') for e in entries}!=set(OFFSETS):raise ValueError('Bundle must contain the four expected images.')
    images={}
    for entry in entries:
        name=entry['name'];path=(folder/name).resolve()
        if path.parent!=folder or int(entry['offset'],0)!=OFFSETS[name]:raise ValueError('Invalid bundle path or flash offset.')
        data=path.read_bytes()
        if not 0<len(data)<=LIMITS[name] or len(data)!=entry['size'] or hashlib.sha256(data).hexdigest()!=entry['sha256']:
            raise ValueError('Bundle size/hash mismatch: '+name)
        images[name]=data
    read_configuration(images['firmware.bin'])
    return manifest,images

def prompt_configuration(current):
    cfg=dict(current)
    env_names={'ssid':'LUMO_WIFI_SSID','password':'LUMO_WIFI_PASSWORD','backend':'LUMO_API_BASE_URL','deviceToken':'LUMO_DEVICE_TOKEN','assistantName':'LUMO_ASSISTANT_NAME'}
    labels={'ssid':'Wi-Fi SSID','password':'Wi-Fi password (blank for open network)','backend':'Your HTTPS backend URL','deviceToken':'Backend device token (not OpenAI key)','assistantName':'Assistant display name'}
    for name,_ in FIELDS:
        if env_names[name] in os.environ:cfg[name]=os.environ[env_names[name]];continue
        if not sys.stdin.isatty():raise ValueError('Interactive settings require a terminal; supply the documented LUMO_* environment variables.')
        if name in ['password','deviceToken']:
            cfg[name]=getpass.getpass(labels[name]+': ')
        else:
            old=cfg[name] if cfg[name] not in ['YOUR_WIFI_NAME','https://ai.example.com'] else ''
            cfg[name]=input(labels[name]+(' ['+old+']' if old else '')+': ').strip() or old
    validate_configuration(cfg);return cfg

def serial_ports():
    try:
        from serial.tools import list_ports
    except ImportError:raise ValueError('Install dependencies first: python -m pip install -r tools/flash-requirements.txt')
    return list(list_ports.comports())

def esptool_command(port,baud):
    if importlib.util.find_spec('esptool') is None:raise ValueError('Install esptool first using flash-requirements.txt.')
    return [sys.executable,'-m','esptool','--chip','esp32','--port',port,'--baud',str(baud),'--before','default_reset','--after','hard_reset']

def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port',help='Serial port, for example COM3 or /dev/ttyUSB0')
    parser.add_argument('--baud',type=int,choices=[115200,230400,460800],default=460800)
    parser.add_argument('--bundle',type=Path,default=default_bundle())
    parser.add_argument('--list-ports',action='store_true')
    parser.add_argument('--dry-run',action='store_true',help='Validate/prepare images without opening any serial port')
    parser.add_argument('--no-configure',action='store_true',help='Keep settings already present in a custom image; dry-run also permits placeholders')
    parser.add_argument('--yes',action='store_true',help='Skip the final flash confirmation')
    args=parser.parse_args(argv)
    if args.list_ports:
        ports=serial_ports()
        for p in ports:print(p.device+' - '+p.description)
        if not ports:print('No serial ports found.')
        return 0
    manifest,images=load_bundle(args.bundle)
    current=read_configuration(images['firmware.bin'])
    if args.no_configure:
        if not args.dry_run:validate_configuration(current)
    else:images['firmware.bin']=personalize(images['firmware.bin'],prompt_configuration(current))
    print('Validated AI-only firmware bundle: '+manifest.get('version','unknown'))
    print('Original ESP32 / 16 MB cube. This replaces its running firmware. NVS and SD are not erased.')
    for name,offset in OFFSETS.items():print('  0x%06x  %-18s %d bytes'%(offset,name,len(images[name])))
    if args.dry_run:
        print('Dry run passed. No serial port opened; nothing flashed.');return 0
    port=args.port
    if not port:
        ports=serial_ports()
        for p in ports:print(p.device+' - '+p.description)
        if not sys.stdin.isatty():raise ValueError('Specify --port.')
        port=input('Cube serial port'+(' ['+ports[0].device+']' if len(ports)==1 else '')+': ').strip()
        if not port and len(ports)==1:port=ports[0].device
    if not port:raise ValueError('No serial port selected.')
    if not args.yes and (not sys.stdin.isatty() or input('Flash cube on '+port+' now? [y/N]: ').strip().lower() not in ['y','yes']):
        print('Cancelled. Nothing flashed.');return 0
    command=esptool_command(port,args.baud)
    # Read hardware identity first. Do not write a 16 MB layout to a smaller board.
    probe=subprocess.run(command+['flash_id'],capture_output=True,text=True)
    if probe.returncode or not re.search(r'Detected flash size:\s*16\s*MB',probe.stdout,re.I):
        raise ValueError('Could not confirm an original ESP32 with 16 MB flash. Close other serial monitors, check USB/port, and retry.')
    # Configured image exists only in a temporary folder and is removed on exit.
    with tempfile.TemporaryDirectory(prefix='lumoqb-ai-flash-') as temporary:
        plan=[]
        for name,offset in OFFSETS.items():
            path=Path(temporary)/name;path.write_bytes(images[name]);plan.extend([hex(offset),str(path)])
        subprocess.run(command+['write_flash','--flash_mode','dio','--flash_freq','40m','--flash_size','16MB']+plan,check=True)
    print('Flash completed and verified by esptool. Cube restarted.');return 0

if __name__=='__main__':
    try:sys.exit(main())
    except KeyboardInterrupt:print('\nCancelled. If a transfer was interrupted, rerun the flasher.');sys.exit(130)
    except (ValueError,OSError,UnicodeError,KeyError,TypeError,json.JSONDecodeError,subprocess.CalledProcessError) as error:
        print('Flasher error: '+str(error),file=sys.stderr);sys.exit(1)
