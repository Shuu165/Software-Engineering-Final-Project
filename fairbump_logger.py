"""
FairBump laptop logger + dashboard
Reads the JSON lines that logger.ino prints, saves every event in SQLite
(fairbump.db) and serves a live dashboard at http://localhost:8000
"""
import argparse
import json
import random
import sqlite3
import threading
import time
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
DB_PATH = HERE / "fairbump.db"
RAW_LOG = HERE / "fairbump_raw.log"        # every line received, as a backup

SPEEDING_ACTIONS = {"raised", "unsafe_to_raise", "outside_hours_speeding"}
FAULT_ACTIONS = {"fault_no_confirm"}
INVALID_ACTIONS = {"invalid_timeout", "invalid_reversed"}

state = {"connected": False, "port": None, "last_line_at": None, "mode": "serial"}
serial_handle = {"ser": None}   # the open port, so typed commands can be sent
db_lock = threading.Lock()


# ---------------------------------------------------------------- database
def db_connect():
    con = sqlite3.connect(DB_PATH, check_same_thread=False)
    con.row_factory = sqlite3.Row
    con.execute("""
        CREATE TABLE IF NOT EXISTS events (
            id           INTEGER PRIMARY KEY AUTOINCREMENT,
            received_at  TEXT NOT NULL,     -- laptop clock, local time
            device_time  TEXT,              -- RTC time from the Uno, once added (Sunday)
            zone_id      TEXT,
            uptime_ms    INTEGER,
            speed_mps    REAL,
            limit_mps    REAL,
            action       TEXT NOT NULL,
            response_ms  INTEGER,
            speeding     INTEGER NOT NULL,  -- 1 if the action means the car was speeding
            raw          TEXT NOT NULL
        )""")
    con.commit()
    return con


def save_event(con, ev, raw):
    action = str(ev.get("action", "unknown"))
    with db_lock:
        con.execute(
            """INSERT INTO events (received_at, device_time, zone_id, uptime_ms, speed_mps,
                                   limit_mps, action, response_ms, speeding, raw)
               VALUES (?,?,?,?,?,?,?,?,?,?)""",
            (datetime.now().isoformat(timespec="seconds"), ev.get("time"), ev.get("zone_id"),
             ev.get("uptime_ms"), ev.get("speed_mps"), ev.get("limit_mps"), action,
             ev.get("response_ms"), 1 if action in SPEEDING_ACTIONS else 0, raw))
        con.commit()


def handle_line(con, line):
    """One line from the Uno. JSON lines are events; '#' lines are debug text."""
    line = line.strip()
    if not line:
        return
    state["last_line_at"] = datetime.now().isoformat(timespec="seconds")
    with open(RAW_LOG, "a", encoding="utf-8") as f:
        f.write(f"{state['last_line_at']}  {line}\n")
    if line.startswith("#"):
        print("   ", line)
        return
    try:
        ev = json.loads(line)
    except json.JSONDecodeError:
        print("  (not JSON, ignored):", line)
        return
    save_event(con, ev, line)
    spd = ev.get("speed_mps")
    print(f"EVENT {ev.get('action'):<24} speed={spd if spd is not None else '-'} m/s"
          f"  response={ev.get('response_ms')} ms")


# ---------------------------------------------------------------- serial reader
def find_port():
    from serial.tools import list_ports
    ports = list(list_ports.comports())
    for p in ports:
        text = f"{p.description} {p.manufacturer or ''}".lower()
        if any(k in text for k in ("arduino", "ch340", "ch341", "usb serial", "wch", "ftdi")):
            return p.device
    return ports[0].device if len(ports) == 1 else None


def serial_loop(con, port_arg, baud):
    import serial
    while True:
        port = port_arg or find_port()
        if not port:
            state.update(connected=False, port=None)
            print("No Arduino port found. Plug in the Uno (or use --port). Retrying in 3 s...")
            time.sleep(3)
            continue
        try:
            with serial.Serial(port, baud, timeout=1) as ser:
                serial_handle["ser"] = ser
                state.update(connected=True, port=port)
                print(f"Connected to {port} at {baud} baud. Waiting for events...")
                while True:
                    raw = ser.readline()
                    if raw:
                        handle_line(con, raw.decode("utf-8", errors="replace"))
        except serial.SerialException as e:
            serial_handle["ser"] = None
            state.update(connected=False)
            print(f"Serial problem on {port}: {e}")
            print("Is the Arduino Serial Monitor still open? Retrying in 3 s...")
            time.sleep(3)


def command_loop():
    """Lines typed in this window are sent to the Uno as Serial Monitor commands."""
    while True:
        try:
            cmd = input().strip()
        except EOFError:
            return
        if not cmd:
            continue
        ser = serial_handle["ser"]
        if ser is None:
            print("  (not connected to the Uno, command not sent)")
            continue
        try:
            ser.write((cmd + "\n").encode())
            print(f"  sent: {cmd}")
        except Exception as e:
            print("  could not send:", e)


def demo_loop(con):
    """Fake passes in the same format as logger.ino, for testing without the Uno."""
    state.update(connected=True, port="DEMO", mode="demo")
    t0 = time.time()
    print("DEMO mode: inventing a pass every 3-6 s.")
    while True:
        time.sleep(random.uniform(3, 6))
        v = round(random.choice([random.uniform(0.2, 0.34), random.uniform(0.36, 0.9)]), 3)
        r = random.random()
        if r < 0.05:
            action, resp = "fault_no_confirm", None
        elif r < 0.10:
            action, resp, v = "invalid_timeout", None, None
        elif r < 0.14:
            action, resp = "exempt_emergency", None
        elif v is not None and v > 0.35:
            action, resp = ("unsafe_to_raise", None) if r < 0.2 else ("raised", random.randint(180, 300))
        else:
            action, resp = "not_speeding", None
        ev = {"zone_id": "ZONE-01", "uptime_ms": int((time.time() - t0) * 1000), "speed_mps": v,
              "limit_mps": 0.35, "action": action, "response_ms": resp}
        handle_line(con, json.dumps(ev, separators=(",", ":")))


# ---------------------------------------------------------------- web dashboard
def query(con, sql, args=()):
    with db_lock:
        return [dict(r) for r in con.execute(sql, args).fetchall()]


def api_summary(con):
    today = datetime.now().strftime("%Y-%m-%d")
    rows = query(con, """
        SELECT COUNT(*) AS passes,
               SUM(speeding) AS speeding,
               SUM(action='raised') AS raised,
               SUM(action IN ('fault_no_confirm')) AS faults,
               SUM(action IN ('invalid_timeout','invalid_reversed')) AS invalid,
               SUM(action='exempt_emergency') AS exempt,
               MAX(speed_mps) AS top_speed,
               MAX(response_ms) AS worst_response
        FROM events WHERE received_at LIKE ?""", (today + "%",))[0]
    hours = query(con, """
        SELECT substr(received_at, 12, 2) AS hour, COUNT(*) AS passes, SUM(speeding) AS speeding
        FROM events WHERE received_at LIKE ? GROUP BY hour ORDER BY hour""", (today + "%",))
    last = query(con, "SELECT action, received_at FROM events ORDER BY id DESC LIMIT 1")
    return {"today": today, "counts": rows, "hours": hours, "last": last[0] if last else None,
            "link": dict(state)}


def api_events(con, limit=60):
    return query(con, "SELECT * FROM events ORDER BY id DESC LIMIT ?", (limit,))


PAGE = r"""<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>FairBump dashboard</title>
<style>
:root{--bg:#f4efe6;--ink:#22201b;--mute:#6b6355;--red:#d8321f;--grn:#2f5d4a;--card:#fffaf1;--line:#ddd2bf}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,sans-serif}
header{background:var(--grn);color:#fff;padding:18px max(4vw,16px);display:flex;flex-wrap:wrap;gap:8px 24px;align-items:center;justify-content:space-between}
h1{margin:0;font-size:28px}#link{font-size:15px}.dot{display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:6px;background:#aaa}
main{padding:20px max(4vw,16px);max-width:1200px;margin:0 auto}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:12px}
.tile{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:12px 14px}
.tile b{display:block;font-size:30px;line-height:1.1}.tile span{color:var(--mute);font-size:14px}
.tile.hot b{color:var(--red)}
h2{font-size:20px;margin:26px 0 8px}
.bars{display:flex;gap:6px;align-items:flex-end;height:150px;background:var(--card);border:1px solid var(--line);border-radius:12px;padding:12px;overflow-x:auto}
.bar{flex:0 0 52px;display:flex;flex-direction:column;justify-content:flex-end;align-items:center;font-size:12px;color:var(--mute);height:100%}
.bar i{display:block;width:100%;background:var(--grn);border-radius:4px 4px 0 0}.bar i.s{background:var(--red)}
table{width:100%;border-collapse:collapse;background:var(--card);border-radius:12px;overflow:hidden;font-size:15px}
th,td{padding:7px 10px;border-bottom:1px solid var(--line);text-align:left;white-space:nowrap}th{color:var(--mute);font-weight:600;font-size:13px}
td.n{text-align:right;font-variant-numeric:tabular-nums}.scroll{overflow-x:auto}
.tag{padding:2px 8px;border-radius:20px;font-size:13px;background:#e7e1d6}.tag.s{background:#f8d3cc;color:#8a1d0f}.tag.f{background:#222;color:#fff}
.note{color:var(--mute);font-size:14px}
</style></head><body>
<header><h1>FairBump dashboard</h1><div id="link"><span class="dot" id="dot"></span><span id="linktxt">connecting…</span></div></header>
<main>
<div class="tiles" id="tiles"></div>
<h2>Passes per hour today <span class="note">(red = speeding)</span></h2>
<div class="bars" id="bars"></div>
<h2>Latest events</h2>
<div class="scroll"><table><thead><tr><th>Time</th><th>Action</th><th class="n">Speed m/s</th><th class="n">≈ km/h (1:24)</th><th class="n">Response ms</th><th>Zone</th></tr></thead><tbody id="rows"></tbody></table></div>
<p class="note">Updates every 2 seconds. Speeding = raised, unsafe_to_raise, outside_hours_speeding. Data file: fairbump.db · <a href="/events.csv">Download all events as CSV</a></p>
</main>
<script>
{
const $=id=>document.getElementById(id);
const el=(tag,txt,cls)=>{const e=document.createElement(tag);if(txt!=null)e.textContent=txt;if(cls)e.className=cls;return e;};
const SPEED=new Set(['raised','unsafe_to_raise','outside_hours_speeding']);
async function tick(){
 try{
  const [s,ev]=await Promise.all([fetch('/api/summary').then(r=>r.json()),fetch('/api/events').then(r=>r.json())]);
  const L=s.link; $('dot').style.background=L.connected?'#7dff9a':'#ff8a7a';
  $('linktxt').textContent=(L.connected?'Connected to '+L.port:'Uno not connected')+(L.last_line_at?' · last line '+L.last_line_at.slice(11):'');
  const c=s.counts, t=$('tiles'); t.replaceChildren();
  [['Passes today',c.passes||0],['Speeding',c.speeding||0,1],['Bump raised',c.raised||0],['Faults',c.faults||0,c.faults?1:0],
   ['Invalid readings',c.invalid||0],['Emergency exempt',c.exempt||0],
   ['Top speed m/s',c.top_speed!=null?c.top_speed.toFixed(2):'–'],['Worst response ms',c.worst_response!=null?c.worst_response:'–',c.worst_response>500?1:0]]
   .forEach(([k,v,hot])=>{const d=el('div',null,'tile'+(hot?' hot':''));d.append(el('b',String(v)),el('span',k));t.append(d);});
  const b=$('bars'); b.replaceChildren(); const max=Math.max(1,...s.hours.map(h=>h.passes));
  if(!s.hours.length) b.append(el('span','No passes yet today','note'));
  s.hours.forEach(h=>{const d=el('div',null,'bar');const sp=el('i',null,'s');sp.style.height=(h.speeding/max*100)+'%';
   const ok=el('i');ok.style.height=((h.passes-h.speeding)/max*100)+'%';d.append(el('span',h.speeding+'/'+h.passes),sp,ok,el('span',h.hour+':00'));b.append(d);});
  const tb=$('rows'); tb.replaceChildren();
  ev.forEach(e=>{const tr=el('tr');const tag=el('span',e.action,'tag'+(SPEED.has(e.action)?' s':e.action.startsWith('fault')?' f':''));
   const a=el('td');a.append(tag);
   tr.append(el('td',(e.device_time||e.received_at).replace('T',' ')),a,
    el('td',e.speed_mps!=null?e.speed_mps.toFixed(3):'–','n'),el('td',e.speed_mps!=null?Math.round(e.speed_mps*3.6*24):'–','n'),
    el('td',e.response_ms!=null?e.response_ms:'–','n'),el('td',e.zone_id||''));tb.append(tr);});
 }catch(err){$('linktxt').textContent='Dashboard lost contact with the Python script';$('dot').style.background='#ff8a7a';}
}
tick();setInterval(tick,2000);
}
</script></body></html>"""


def make_handler(con):
    class Handler(BaseHTTPRequestHandler):
        def _send(self, body, ctype):
            data = body.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            if self.path == "/" or self.path.startswith("/?"):
                self._send(PAGE, "text/html; charset=utf-8")
            elif self.path == "/api/summary":
                self._send(json.dumps(api_summary(con)), "application/json")
            elif self.path == "/api/events":
                self._send(json.dumps(api_events(con)), "application/json")
            elif self.path == "/events.csv":
                import csv, io
                rows = query(con, "SELECT * FROM events ORDER BY id")
                buf = io.StringIO()
                cols = ["id", "received_at", "device_time", "zone_id", "uptime_ms", "speed_mps",
                        "limit_mps", "action", "response_ms", "speeding"]
                w = csv.writer(buf); w.writerow(cols)
                for r in rows: w.writerow([r[c] for c in cols])
                data = buf.getvalue().encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/csv; charset=utf-8")
                self.send_header("Content-Disposition", "attachment; filename=fairbump_events.csv")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            else:
                self.send_error(404)

        def log_message(self, *args):   # keep the terminal for event lines
            pass
    return Handler


# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser(description="FairBump laptop logger + dashboard")
    ap.add_argument("--port", help="serial port, e.g. COM4 or /dev/ttyUSB0 (default: auto)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--web", type=int, default=8000, help="dashboard port (default 8000)")
    ap.add_argument("--demo", action="store_true", help="fake passes, no Uno needed")
    args = ap.parse_args()

    con = db_connect()
    reader = demo_loop if args.demo else serial_loop
    reader_args = (con,) if args.demo else (con, args.port, args.baud)
    threading.Thread(target=reader, args=reader_args, daemon=True).start()
    if not args.demo:
        threading.Thread(target=command_loop, daemon=True).start()

    server = ThreadingHTTPServer(("127.0.0.1", args.web), make_handler(con))
    print(f"Dashboard: http://localhost:{args.web}   (database: {DB_PATH.name})   Ctrl+C to stop")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped. Your events are saved in", DB_PATH)


if __name__ == "__main__":
    main()
