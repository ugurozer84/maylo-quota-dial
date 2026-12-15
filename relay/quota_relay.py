#!/usr/bin/env python3
"""Serve the Maylo v1 contract from an explicit local source. No provider calls."""
import argparse, hmac, ipaddress, json, re, stat, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

PROVIDERS=('gemini','claude','openai')
ALLOWED_LAN=tuple(map(ipaddress.ip_network,('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16')))
TOKEN=re.compile(r'[A-Za-z0-9_-]{24,96}')
LABEL=re.compile(r'[A-Za-z0-9 -]{1,11}')

def config(path):
    if path.stat().st_mode&0o077: raise SystemExit('Config must be private: chmod 600')
    cfg=json.loads(path.read_text())
    host=ipaddress.ip_address(cfg['bind'])
    nets=[ipaddress.ip_network(v) for v in cfg['allow']]
    if host.version!=4 or not any(host in n for n in ALLOWED_LAN): raise SystemExit('Use a specific RFC1918 bind IP')
    if not nets or not all(n.version==4 and n.prefixlen>=24 and any(n.subnet_of(b) for b in ALLOWED_LAN) for n in nets):
        raise SystemExit('Allow list must be RFC1918 /24 or narrower')
    if not TOKEN.fullmatch(cfg['token']): raise SystemExit('Invalid local relay token')
    if not 1024<=int(cfg.get('port',8776))<=65535: raise SystemExit('Invalid port')
    if cfg.get('readings_file'):
        p=Path(cfg['readings_file']).expanduser()
        cfg['readings_file']=p if p.is_absolute() else path.parent/p
    return cfg,nets

def bounded(v,lo,hi):
    return type(v) is int and lo<=v<=hi

def wire(raw,now=None,age=0,demo=False):
    now=int(time.time()) if now is None else now
    raw=raw if isinstance(raw,dict) and raw.get('version')==1 else {}
    out={'version':1,'demo':bool(demo)}
    for p in PROVIDERS:
        windows=raw.get(p)
        windows=windows if isinstance(windows,dict) and 0<=age<=600 else {}
        res={'first':{},'second':{}}
        for slot in res:
            v=windows.get(slot)
            if not isinstance(v,dict) or not bounded(v.get('remaining'),0,100): continue
            label=v.get('label','QUOTA')
            if not isinstance(label,str) or not LABEL.fullmatch(label): label='QUOTA'
            reset=v.get('resetAt')
            if bounded(reset,1,2**53-1):
                if reset<=now: continue
                left=reset-now
            else: left=max(0,v.get('resetIn',0)-age) if bounded(v.get('resetIn'),0,32*86400) else 0
            res[slot]={'remaining':v['remaining'],'label':label.upper(),'resetIn':min(32*86400,left)}
        out[p]=res
    h=raw.get('server')
    if isinstance(h,dict) and bounded(h.get('updatedAt'),now-600,now+30):
        st=h.get('status')
        if st in ('ok','degraded','offline','unknown'):
            o={'status':st,'updatedAt':h['updatedAt']}
            for k in ('cpuPct','ramPct','diskPct'):
                if bounded(h.get(k),0,100):o[k]=h[k]
            if bounded(h.get('uptimeSec'),0,2**32-1):o['uptimeSec']=h['uptimeSec']
            if type(h.get('siteUp')) is bool:o['siteUp']=h['siteUp']
            out['server']=o
    return out

def collect(cfg,demo=False,now=None):
    now=int(time.time()) if now is None else now
    if demo:
        sample=json.loads(Path(__file__).with_name('readings.example.json').read_text())
        sample['server']['updatedAt']=now
        return wire(sample,now,demo=True)
    try:
        p=cfg['readings_file']
        with Path(p).open('rb') as f:
            import os
            st=os.fstat(f.fileno())
            if not stat.S_ISREG(st.st_mode) or st.st_mode&0o077 or st.st_size>16384: return wire({},now)
            raw=json.loads(f.read(16385))
        return wire(raw,now,max(0,now-int(st.st_mtime)))
    except (KeyError, ValueError, TypeError, OSError, UnicodeError):
        return wire({},now)

def server(cfg,nets,demo=False):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def setup(self):
            self.request.settimeout(4)
            super().setup()
        def do_GET(self):
            if self.path!='/v1/quota': self.send_error(404);return
            if not any(ipaddress.ip_address(self.client_address[0]) in n for n in nets): self.send_error(403);return
            if not hmac.compare_digest(self.headers.get('Authorization','').encode(),('Bearer '+cfg['token']).encode()):
                self.send_error(401);return
            payload=json.dumps(collect(cfg,demo),separators=(',',':')).encode()
            self.send_response(200)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(payload)))
            self.send_header('Cache-Control','no-store')
            self.end_headers();self.wfile.write(payload)
    return ThreadingHTTPServer((cfg['bind'],int(cfg.get('port',8776))),Handler)

if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('--demo',action='store_true',help='Serve explicitly labeled sample data.')
    ap.add_argument('--check',action='store_true',help='Print availability only.')
    ap.add_argument('--config',type=Path,default=Path.home()/'.config/maylo-quota/relay.json')
    a=ap.parse_args()
    cfg,nets=config(a.config)
    if a.check:
        payload=collect(cfg,a.demo)
        print(json.dumps({p:any('remaining' in s for s in payload[p].values()) for p in PROVIDERS}))
    else:
        with server(cfg,nets,a.demo) as http:http.serve_forever()
