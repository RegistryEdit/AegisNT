"""测试实际快照实验室解析器，无需加载驱动或界面。"""
import json
import os
import subprocess
import tempfile
from pathlib import Path

exe = Path(os.environ.get('AEGISNT_TEST_EXE', Path(__file__).resolve().parents[1] / 'Bin' / 'AegisNT.exe'))
checks = 0
with tempfile.TemporaryDirectory(prefix='aegis-snapshot-') as directory:
    root = Path(directory)
    for version in (1, 2):
        doc = {'Meta': {'SchemaVersion': version, 'MachineName': 'fixture'}, 'Processes': [], 'Drivers': [], 'Callbacks': []}
        if version == 2:
            doc['Collections'] = {'service': {'schemaVersion': 2, 'domain': 'service', 'machine': 'fixture', 'parameters': {}, 'records': [{'key': 'fixture', 'start': 3}]}}
        src, out = root / f'v{version}.json', root / f'v{version}-out.json'
        src.write_text(json.dumps(doc), encoding='utf-8')
        result = subprocess.run([str(exe), '--snapshot-verify', str(src), str(out)], capture_output=True, timeout=30)
        assert result.returncode == 0, result.stderr
        loaded = json.loads(out.read_text(encoding='utf-8'))
        assert loaded['Meta']['SchemaVersion'] == version
        assert loaded.get('Collections') == doc.get('Collections')
        checks += 3
        assert subprocess.run([str(exe), '--snapshot-verify', str(out)], capture_output=True, timeout=30).returncode == 0
        checks += 1
    for doc in (
        {'Meta': {'SchemaVersion': 9}, 'Processes': [], 'Drivers': [], 'Callbacks': []},
        {'Meta': {'SchemaVersion': 2}, 'Processes': [], 'Drivers': [], 'Callbacks': []},
        {'Meta': {'SchemaVersion': 2}, 'Processes': [], 'Drivers': [], 'Callbacks': [], 'Collections': {'service': {}}},
        {'Meta': {'SchemaVersion': 1}, 'Processes': [False], 'Drivers': [], 'Callbacks': []},
    ):
        src = root / 'invalid.json'
        src.write_text(json.dumps(doc), encoding='utf-8')
        assert subprocess.run([str(exe), '--snapshot-verify', str(src)], capture_output=True, timeout=30).returncode == 1
        checks += 1
print(f'{checks} snapshot assertions passed')
