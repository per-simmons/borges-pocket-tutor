#!/bin/bash
# Puts Borges on the board and shows the live conversation.
# ./go.sh --wifi changes the Wi-Fi (WIFI_NAME="..." skips the name question). ./go.sh --character also shows the character on the screen.
# ./go.sh --no-monitor loads it and stops, without the live view (use this from Claude Code).
set -e
cd "$(dirname "$0")"
# A .env next to this folder can hold WIFI_NAME, WIFI_PASSWORD, ELEVENLABS_AGENT_ID and AGENT_SITE. Nothing in it is printed.
if [ -f ../.env ]; then
  python3 - <<'PY'
import glob, json, os, re
env = dict(l.strip().split('=', 1) for l in open('../.env') if '=' in l and not l.lstrip().startswith('#'))
env = {k: v.strip().strip('"') for k, v in env.items()}
def put(path, text, mode=0o644):
    if os.path.exists(path) and open(path).read() == text: return   # unchanged, so nothing rebuilds
    with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, mode), 'w') as f: f.write(text)
q = lambda s: json.dumps(s, ensure_ascii=False)
if env.get('WIFI_NAME'):
    put('main/wifi_secrets.h', f"#pragma once\n#define WIFI_SSID {q(env['WIFI_NAME'])}\n#define WIFI_PASSWORD {q(env.get('WIFI_PASSWORD', ''))}\n", 0o600)
for path in ['sdkconfig'] + glob.glob('sdkconfig.*.full'):
    if not os.path.exists(path): continue
    t = open(path).read()
    for key, val in (('CONFIG_BORGES_AGENT_ID', env.get('ELEVENLABS_AGENT_ID')), ('CONFIG_BORGES_SITE', env.get('AGENT_SITE'))):
        if val is None: continue
        line = f'{key}={q(val)}'
        t = re.sub(rf'^{key}=.*$', lambda _: line, t, flags=re.M) if re.search(rf'^{key}=', t, re.M) else t.rstrip() + '\n' + line + '\n'
    put(path, t)
PY
fi
if [ ! -f main/wifi_secrets.h ] || [[ " $* " == *" --wifi "* ]]; then
  python3 - <<'PY'
import getpass, json, os, sys
sys.stdin = open('/dev/tty')
ssid = os.environ.get('WIFI_NAME') or input('Wi-Fi name (2.4 GHz): ')
print('Wi-Fi:', ssid)
pw = getpass.getpass('Wi-Fi password (hidden): ')
q = lambda s: json.dumps(s, ensure_ascii=False)
fd = os.open('main/wifi_secrets.h', os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, 'w') as f:
    f.write(f'#pragma once\n#define WIFI_SSID {q(ssid)}\n#define WIFI_PASSWORD {q(pw)}\n')
PY
fi
. "${IDF_EXPORT:-$HOME/esp/esp-idf-v5.5.7/export.sh}" >/dev/null
# Espressif's USB vendor ID, so a plugged-in phone is never picked
PORT=$(python -c "from serial.tools import list_ports as l; print(next((p.device for p in l.comports() if p.vid==0x303a), ''))")
if [ -z "$PORT" ]; then
  echo "Board not found. Use a USB-C data cable in the main unit. Still nothing: hold BOOT, tap RESET, let go of BOOT, run this again."
  exit 1
fi
# board.log keeps a copy of the live output for troubleshooting
ARGS=()
if [[ " $* " == *" --character "* ]]; then
  ARGS=(-B build_character -D SDKCONFIG=sdkconfig.character.full -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.character")
fi
if [[ " $* " == *" --no-monitor "* ]]; then
  idf.py ${ARGS[@]+"${ARGS[@]}"} -p "$PORT" flash
  echo "Flashed. Borges starts on its own in a few seconds."
  exit
fi
script -q -t 0 board.log idf.py ${ARGS[@]+"${ARGS[@]}"} -p "$PORT" flash monitor
