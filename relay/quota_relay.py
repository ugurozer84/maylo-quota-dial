#!/usr/bin/env python3
"""Read known usage windows only. Cache normalized data; never serve provider output."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import hmac
import ipaddress
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import threading
import time

OPENCLAW = shutil.which('openclaw') or 'openclaw'
CODEXBAR = shutil.which('codexbar') or 'codexbar'
PROVIDERS = ('gemini', 'claude', 'openai')
ALLOWED_LAN = tuple(map(ipaddress.ip_network, ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')))

def command(args,timeout=20):
    try:
        p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                           timeout=timeout, stdin=subprocess.DEVNULL, check=False)
        if len(p.stdout) > 1_000_000: return None
        for i, c in enumerate(p.stdout):
            if c in '[{':
                try: return json.loads(p.stdout[i:])
                except ValueError: continue
    except (OSError, subprocess.TimeoutExpired): pass
    return None

def reset_epoch(raw):
    if isinstance(raw, str):
        try: return int(datetime.fromisoformat(raw.replace('Z', '+00:00')).timestamp())
        except ValueError: return 0
    if isinstance(raw, (int,float)) and math.isfinite(raw):
        return int(raw / 1000 if raw > 10**11 else raw)
    return 0

def compact_label(raw, minutes=None):
    if isinstance(minutes, (int,float)) and 0 < minutes <= 50000:
        return {300:'5H',1440:'DAY',10080:'WEEK',43200:'MONTH'}.get(
            minutes, f'{int(minutes)//60}H' if minutes>=60 and minutes%60==0 else f'{int(minutes)}MIN')
    k = str(raw or '').strip().lower()
    if k in ('daily','day','24h'): return 'DAY'
    if k in ('weekly','week','7d'): return 'WEEK'
    if k in ('monthly','month','30d','monthly allowance'): return 'MONTH'
    if k in ('gemini pro','gemini flash'): return k.upper().replace('GEMINI ','')
    if re.fullmatch(r'[1-9][0-9]{0,2}h', k): return k.upper()
    if k == 'session': return 'SESSION'
    return 'QUOTA'

def normalize(w, label=None):
    if not isinstance(w,dict): return {}
    if w.get('usageKnown') is False or str(w.get('dataConfidence','')).lower() == 'unknown': return {}
    remaining=w.get('remainingPercent'); used=w.get('usedPercent')
    if not isinstance(remaining,(int,float)) and isinstance(used,(int,float)): remaining=100-used
    if isinstance(remaining,bool) or not isinstance(remaining,(int,float)) or not 0<=remaining<=100: return {}
    resets=next((w.get(k) for k in ('resetsAt','resetAt','resetsAtMs','resetAtMs','resetTime') if w.get(k)),0)
    return {'remaining':int(round(remaining)),
            'label':compact_label(label or w.get('label') or w.get('name'),w.get('windowMinutes')),
            '_epoch':reset_epoch(resets)}

def pair(windows):
    kind_order={'5H':0,'SESSION':0,'DAY':1,'WEEK':2,'MONTH':3}
    valid=[x for x in windows if x];valid.sort(key=lambda m:kind_order.get(m['label'],4))
    return {'first':valid[0] if valid else {}, 'second':valid[1] if len(valid)>1 else {}}

def parse_openclaw_usage(doc):
    result={'openai':{},'gemini':{}}
    if not isinstance(doc,dict): return result
    for p in (doc.get('usage') or {}).get('providers',[]):
        if not isinstance(p,dict): continue
        provider=str(p.get('provider','')).lower()
        windows=[normalize(w) for w in p.get('windows',[])]
        if 'codex' in provider or provider=='openai':
            result['openai']=pair(windows)
        elif provider in ('google','google-ai-ultra','google-ai-ultra-plan'):
            # Only the explicit monthly OpenClaw plan allowance is comparable.
            # The Gemini web app and Antigravity use separate quotas.
            result['gemini']=pair(w for w in windows if w and w['label']=='MONTH')
    return result

def openclaw_usage(agent=None):
    args=[OPENCLAW,'status','--usage','--json','--timeout','12000']
    if isinstance(agent,str) and re.fullmatch(r'[a-zA-Z0-9_-]{1,64}',agent):
        args.extend(['--agent',agent])
    return parse_openclaw_usage(command(args))

def codexbar(provider,source='cli'):
    doc=command([CODEXBAR,'usage','--provider',provider,'--source',source,'--no-credits','--json'])
    if isinstance(doc,dict): doc=[doc]
    if not isinstance(doc,list): return {}
    for p in doc:
        if not isinstance(p,dict) or p.get('provider')!=provider: continue
        usage=p.get('usage')
        if not isinstance(usage,dict): continue
        return pair(normalize(usage.get(k)) for k in ('primary','secondary','tertiary'))
    return {}

def google_monthly_helper(cfg):
    # This opt-in is controlled only by the owner of the mode-0600 local config.
    # The executable should query an already authorized official source, then
    # print only the monthly quota result. No shell or OAuth token plumbing.
    args=cfg.get('google_usage_command')
    if not isinstance(args,list) or not 1<=len(args)<=8 or not all(
        isinstance(v,str) and 0<len(v)<=1024 and '\x00' not in v for v in args
    ):
        return {}
    if not os.path.isabs(args[0]): return {}
    doc=command(args,timeout=50)
    if not isinstance(doc,dict) or doc.get('present') is not True or doc.get('available') is not True:
        return {}
    return pair([normalize({'remainingPercent':doc.get('remainingPercent'),
                            'label':'Monthly allowance','resetAt':doc.get('resetAt')})])

def collect(cfg):
    with ThreadPoolExecutor(max_workers=2) as pool:
        agent=cfg.get('openclaw_agent') or os.environ.get('MAYLO_OPENCLAW_AGENT')
        openclaw=pool.submit(openclaw_usage,agent)
        claude=pool.submit(codexbar,'claude',cfg.get('claude_source','cli'))
        result=openclaw.result()
        if not result.get('gemini',{}).get('first'):
            result['gemini']=pool.submit(google_monthly_helper,cfg).result()
        result['claude']=claude.result()
        return result

def wire(cache, now=None):
    now=int(time.time()) if now is None else now
    result={'version':1}
    for name in PROVIDERS:
        out={'first':{'label':'MONTH'} if name=='gemini' else {},'second':{}}
        entry=cache.get(name)
        if entry and 0<=now-entry[0]<=600:
            for slot in out:
                value=entry[1].get(slot) or {}
                if 'remaining' in value:
                    epoch=value.get('_epoch',0)
                    if epoch and epoch<=now: continue
                    out[slot]={'remaining':value['remaining'],'label':value['label'],'resetIn':max(0,epoch-now)}
        result[name]=out
    return result

def config(path):
    if path.stat().st_mode&0o077: raise SystemExit('Config must be private: chmod 600')
    cfg=json.loads(path.read_text())
    host=ipaddress.ip_address(cfg['bind'])
    nets=[ipaddress.ip_network(v) for v in cfg['allow']]
    if host.version!=4 or not any(host in n for n in ALLOWED_LAN): raise SystemExit('Use a specific RFC1918 bind IP')
    if not nets or not all(n.version==4 and n.prefixlen>=24 and any(n.subnet_of(b) for b in ALLOWED_LAN) for n in nets):
        raise SystemExit('Allow list must be RFC1918 /24 or narrower')
    token=cfg['token']
    if not isinstance(token,str) or not re.fullmatch('[a-zA-Z0-9_-]{24,96}',token): raise SystemExit('Invalid local relay token')
    if cfg.get('claude_source','cli') not in ('cli','oauth'):
        raise SystemExit('Only explicit cli/oauth source allowed')
    if not 1024<=int(cfg.get('port',8776))<=65535: raise SystemExit('Invalid port')
    return cfg,nets

def serve(cfg,nets):
    readings={}
    lock=threading.Lock()
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args): pass
        def setup(self):
            self.request.settimeout(4)
            super().setup()
        def do_GET(self):
            if self.path!='/v1/quota': self.send_error(404);return
            ip=ipaddress.ip_address(self.client_address[0])
            if not any(ip in n for n in nets): self.send_error(403);return
            if not hmac.compare_digest(self.headers.get('Authorization','').encode(),('Bearer '+cfg['token']).encode()):
                self.send_error(401);return
            with lock: payload=json.dumps(wire(readings), separators=(',',':')).encode()
            self.send_response(200)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(payload)))
            self.send_header('Cache-Control','no-store')
            self.end_headers();self.wfile.write(payload)
    def refresh():
        while True:
            now=int(time.time())
            try: values=collect(cfg)
            except (TypeError,AttributeError,ValueError): values={}
            with lock:
                for p,v in values.items():
                    if v.get('first'): readings[p]=(now,v)
            time.sleep(240)
    with ThreadingHTTPServer((cfg['bind'],int(cfg.get('port',8776))),Handler) as http:
        thread=threading.Thread(target=refresh,daemon=True);thread.start()
        http.serve_forever()

if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('--check',action='store_true',help='Print only availability, no numbers or account data.')
    ap.add_argument('--config',type=Path,default=Path.home()/'.config/maylo-quota/relay.json')
    args=ap.parse_args()
    if args.check:
        cfg=config(args.config)[0] if args.config.exists() else {}
        report=collect(cfg)
        print(json.dumps({p:'available' if v.get('first') else 'unavailable' for p,v in report.items()}))
    else: serve(*config(args.config))
