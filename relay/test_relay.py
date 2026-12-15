import contextlib, http.client, ipaddress, json, tempfile, threading, time, unittest
from pathlib import Path
import quota_relay as r

TOKEN='ONLY_A_SYNTHETIC_VALUE_1234567890'
class RelayTest(unittest.TestCase):
    def test_wire_ignores_private_extra_fields(self):
        now=1700000001
        raw={'version':1,'gemini':{'first':{'label':'month','remaining':80,'resetAt':now+100,'private':'never'}},
             'server':{'status':'ok','updatedAt':now,'cpuPct':0,'ramPct':False,'diskPct':101,'siteUp':True,'host':'never'}}
        out=r.wire(raw,now)
        self.assertEqual(out['gemini']['first'],dict(label='MONTH',remaining=80,resetIn=100))
        self.assertEqual(out['claude'],dict(first={},second={}))
        self.assertEqual(out['server'],dict(status='ok',updatedAt=now,cpuPct=0,siteUp=True))
        self.assertNotIn('never',json.dumps(out))
        self.assertNotIn('server',r.wire(raw,now+701))
        self.assertFalse(r.wire(raw,now+101)['gemini']['first'])
    def test_does_not_change_unknown_or_stale_to_zero(self):
        sample={'version':1,'claude':{'first':{'remaining':False}}}
        self.assertEqual(r.wire(sample)['claude']['first'],{})
        sample['claude']['first']['remaining']=0
        self.assertEqual(r.wire(sample,1700000001,601)['claude']['first'],{})
        self.assertEqual(r.wire(sample)['claude']['first']['remaining'],0)
    def test_file_permissions_and_demo(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'data.json'
            p.write_text('{"version":1,"openai":{"first":{"remaining":73}}}')
            p.chmod(0o644)
            self.assertEqual(r.collect({'readings_file':p})['openai']['first'],{})
            p.chmod(0o600)
            self.assertEqual(r.collect({'readings_file':p})['openai']['first']['remaining'],73)
        self.assertTrue(r.collect({},True)['demo'])
    def test_live_http_contract_and_auth(self):
        cfg={'bind':'127.0.0.1','port':0,'token':TOKEN}
        with r.server(cfg,[ipaddress.ip_network('127.0.0.1/32')],True) as s:
            worker=threading.Thread(target=s.serve_forever);worker.start()
            try:
                c=http.client.HTTPConnection('127.0.0.1',s.server_port,timeout=3)
                c.request('GET','/v1/quota')
                z=c.getresponse();self.assertEqual(z.status,401);z.read()
                c.request('GET','/v1/quota',headers={'Authorization':'Bearer '+TOKEN})
                z=c.getresponse();self.assertEqual(z.status,200);v=json.loads(z.read())
                self.assertTrue(v['demo']);self.assertIn('server',v)
                c.request('GET','/root-action',headers={'Authorization':'Bearer '+TOKEN})
                z=c.getresponse();self.assertEqual(z.status,404);z.read();c.close()
            finally:s.shutdown();worker.join()
if __name__=='__main__':unittest.main()
