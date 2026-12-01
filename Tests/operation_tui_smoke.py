"""通过真实的隔离 TUI 验证操作分派和取消。"""
import json
import os
import shutil
import re
import time
from terminal_smoke import APP, OUT, Terminal, prepare


def wait_new_task(terminal, previous):
    until = time.monotonic() + 8
    while time.monotonic() < until:
        ids = re.findall(r'Task: ([a-f0-9-]{36})', terminal.text())
        fresh = [value for value in ids if value not in previous]
        if fresh:
            return fresh[-1]
        time.sleep(.05)
    raise AssertionError(terminal.text()[-4000:])


def wait_finished(task_id):
    path = APP / 'Data' / 'Operations' / f'{task_id}.jsonl'
    until = time.monotonic() + 8
    while time.monotonic() < until:
        if path.exists():
            lines = path.read_text(encoding='utf-8').splitlines()
            try:
                events = [json.loads(line) for line in lines]
            except json.JSONDecodeError:
                time.sleep(.05)
                continue
            if events and events[-1].get('event') == 'finished':
                return events
        time.sleep(.05)
    raise AssertionError(f'task did not finish: {task_id}')


prepare()
if os.environ.get('AEGISNT_TEST_EXE'):
    shutil.copy2(os.environ['AEGISNT_TEST_EXE'], APP / 'AegisNT.exe')
terminal = Terminal('--skip-login')
try:
    terminal.wait('Guest session ready (--skip-login)')
    terminal.send('ops thread\r')
    terminal.wait('watch :')
    terminal.send('ops registry capture view=wrong\r')
    terminal.wait('select an available value')
    previous = set(re.findall(r'Task: ([a-f0-9-]{36})', terminal.text()))
    terminal.send(f'ops thread capture pid={terminal.process.pid}\r')
    task = wait_new_task(terminal, previous)
    events = wait_finished(task)
    assert events[-1]['failed'] == 0
    item = next(e['result'] for e in events if e['event'] == 'item')
    snapshot = json.loads(open(item['finalPath'], encoding='utf-8').read())
    assert any(row.get('pid') == terminal.process.pid for row in snapshot['records'])
    previous.add(task)
    terminal.send('ops process watch interval=500 samples=120\r')
    watch = wait_new_task(terminal, previous)
    terminal.send(f'task-cancel {watch}\r')
    assert wait_finished(watch)[-1]['state'] == 'Cancelled'
    (OUT / 'operation-tui-results.json').write_text(json.dumps({'passed': True, 'checks': ['mode listing', 'invalid view rejection', 'native thread capture', 'watch cancellation']}), encoding='utf-8')
    print('PASS: TUI mode listing, validation, thread capture and cancellation')
finally:
    terminal.close()
