import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
from contextlib import redirect_stdout
from io import StringIO
from types import SimpleNamespace

spec=importlib.util.spec_from_file_location('flash_cube',Path(__file__).with_name('flash_cube.py'))
flash=importlib.util.module_from_spec(spec);spec.loader.exec_module(flash)
CFG={'ssid':'Test WiFi','password':'test-password','backend':'https://ai.example.org','deviceToken':'test-token-123456789012345678901234567890','assistantName':'Nova'}

def image():
    header=bytearray(24);header[0]=0xe9;header[1]=1;header[23]=1
    payload=flash.MAGIC+b'\0'*(flash.CONFIG_SIZE-32)+b'trailing segment data'
    result=header+struct.pack('<II',0x3ffb0000,len(payload))+payload
    checksum=0xef
    for value in payload:checksum^=value
    result.extend(b'\0'*((len(result)|15)-len(result)));result.append(checksum)
    result.extend(hashlib.sha256(result).digest());return bytes(result)

class FlashTests(unittest.TestCase):
    def test_dry_run_uses_settings_without_serial_access_or_printing_secrets(self):
        images={name:(image() if name=='firmware.bin' else b'image') for name in flash.OFFSETS}
        env=dict(zip(['LUMO_WIFI_SSID','LUMO_WIFI_PASSWORD','LUMO_API_BASE_URL','LUMO_DEVICE_TOKEN','LUMO_ASSISTANT_NAME'],[CFG[key] for key,_ in flash.FIELDS]))
        output=StringIO()
        with patch.object(flash,'load_bundle',return_value=({'version':'test'},images)),patch.dict(flash.os.environ,env),patch.object(flash.subprocess,'run',side_effect=AssertionError('Serial must not be touched')),redirect_stdout(output):
            self.assertEqual(flash.main(['--dry-run']),0)
        self.assertNotIn(CFG['password'],output.getvalue());self.assertNotIn(CFG['deviceToken'],output.getvalue())

    def test_flash_probes_capacity_first_then_writes_only_the_fixed_offsets(self):
        images={name:(flash.personalize(image(),CFG) if name=='firmware.bin' else b'image') for name in flash.OFFSETS};paths=[]
        def run(command,**kwargs):
            if command[-1]=='flash_id':return SimpleNamespace(returncode=0,stdout='Detected flash size: 16MB')
            self.assertIn('write_flash',command)
            plan=command[-8:]
            self.assertEqual(plan[::2],[hex(v) for v in flash.OFFSETS.values()])
            for path in plan[1::2]:self.assertTrue(Path(path).is_file());paths.append(Path(path))
            self.assertEqual(flash.read_configuration(Path(plan[-1]).read_bytes()),CFG)
            return SimpleNamespace(returncode=0)
        with patch.object(flash,'load_bundle',return_value=({'version':'test'},images)),patch.object(flash.importlib.util,'find_spec',return_value=object()),patch.object(flash.subprocess,'run',side_effect=run) as calls,redirect_stdout(StringIO()):
            self.assertEqual(flash.main(['--port','COM_TEST','--yes','--no-configure']),0);self.assertEqual(calls.call_count,2)
        self.assertTrue(all(not path.exists() for path in paths))
        with patch.object(flash,'load_bundle',return_value=({'version':'test'},images)),patch.object(flash.importlib.util,'find_spec',return_value=object()),patch.object(flash.subprocess,'run',return_value=SimpleNamespace(returncode=0,stdout='Detected flash size: 4MB')) as calls,redirect_stdout(StringIO()):
            with self.assertRaises(ValueError):flash.main(['--port','COM_TEST','--yes','--no-configure'])
            self.assertEqual(calls.call_count,1)

    def test_patch_round_trip_repairs_both_integrity_checks_and_preserves_other_data(self):
        original=image();patched=flash.personalize(original,CFG)
        self.assertEqual(flash.read_configuration(patched),CFG)
        spans,checksum,digest=flash.image_layout(patched)
        self.assertNotEqual(original[checksum],patched[checksum]);self.assertNotEqual(original[digest:],patched[digest:])
        at=flash.config_location(original,spans)
        self.assertEqual(original[:at],patched[:at]);self.assertEqual(original[at+flash.CONFIG_SIZE:checksum],patched[at+flash.CONFIG_SIZE:checksum])

    def test_corrupt_truncated_signed_or_wrong_chip_images_rejected(self):
        original=image()
        for changed in [original[:-1],original+b'extra',bytes([0])+original[1:],original[:24]+bytes([original[24]^1])+original[25:]]:
            with self.assertRaises(ValueError):flash.image_layout(changed)
        changed=bytearray(original);changed[12]=9
        with self.assertRaises(ValueError):flash.image_layout(changed)

    def test_byte_limits_and_credentials_validated(self):
        for key,value in [('ssid','x'*33),('ssid','é'*17),('password','short'),('deviceToken','sk-'+('x'*40)),('deviceToken','short'),('backend','http://ai.example.org'),('backend','https://user:secret@ai.example.org'),('backend','https://ai.example.org/'),('assistantName','x'*25),('ssid','bad\0ssid')]:
            with self.subTest(key=key):
                with self.assertRaises(ValueError):flash.personalize(image(),{**CFG,key:value})
        flash.validate_configuration({**CFG,'ssid':'é'*16,'password':''})

    def test_bundles_enforce_hash_size_paths_and_fixed_offsets(self):
        with tempfile.TemporaryDirectory() as directory:
            folder=Path(directory);entries=[]
            for name,offset in flash.OFFSETS.items():
                data=image() if name=='firmware.bin' else b'test image'
                (folder/name).write_bytes(data);entries.append({'name':name,'offset':hex(offset),'size':len(data),'sha256':hashlib.sha256(data).hexdigest()})
            manifest={'format':1,'chip':'esp32','flashSize':'16MB','files':entries}
            path=folder/'manifest.json';path.write_text(json.dumps(manifest));flash.load_bundle(folder)
            (folder/'bootloader.bin').write_bytes(b'bad')
            with self.assertRaises(ValueError):flash.load_bundle(folder)
            entries[0]['name']='../outside.bin';path.write_text(json.dumps(manifest))
            with self.assertRaises(ValueError):flash.load_bundle(folder)

    def test_real_prebuilt_bundle_personalizes_without_changing_size(self):
        folder=Path(__file__).resolve().parent.parent/'firmware/ai_assistance'
        if not (folder/'manifest.json').exists():self.skipTest('Run package_flasher.py first')
        _,images=flash.load_bundle(folder);patched=flash.personalize(images['firmware.bin'],CFG)
        self.assertEqual(len(patched),len(images['firmware.bin']));self.assertEqual(flash.read_configuration(patched),CFG)

if __name__=='__main__':unittest.main()
