import secrets
import json
import multiprocessing
import socket
import time
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen
import quota_relay as r

SAMPLE=secrets.token_urlsafe(32)
def stub(_):
    return {'openai':r.pair([r.normalize({'usedPercent':29,'label':'Week'}),
                             r.normalize({'usedPercent':45,'label':'5h'})])}

def fixture(port, token):
    import ipaddress
    with patch.object(r,'collect',stub):
        r.serve({'bind':'127.0.0.1','port':port,'token':token},[ipaddress.ip_network('127.0.0.1/32')])

class RelayTest(unittest.TestCase):
    def test_fields_and_expiry(self):
        data=r.pair([r.normalize({'usedPercent':29,'label':'Week','resetsAt':1700000060000}),
                     r.normalize({'usedPercent':45,'label':'5h','secret':'do not copy'})])
        self.assertEqual(data['first']['remaining'],55)
        payload=r.wire({'openai':(1700000000,data)},1700000000)
        self.assertEqual(payload['openai']['second'],{'remaining':71,'label':'WEEK','resetIn':60})
        self.assertEqual(payload['gemini']['first'],{'label':'MONTH'})
        self.assertNotIn('secret',json.dumps(payload))
        self.assertEqual(r.wire({'openai':(1700000000,data)},1700000060)['openai']['second'],{})
        self.assertEqual(r.wire({'openai':(1700000000,data)},1700000601)['openai']['first'],{})
        self.assertEqual(r.normalize({'usedPercent':100,'usageKnown':False}),{})
        self.assertEqual(r.normalize({'usedPercent':100,'label':'not-a-window-label'})['label'],'QUOTA')
    def test_openclaw_active_google_monthly_only(self):
        data=r.parse_openclaw_usage({'usage':{'providers':[
            {'provider':'google','windows':[{'usedPercent':7,'label':'5h'},{'remainingPercent':65,'label':'Month'}]},
            {'provider':'openai','windows':[{'usedPercent':18,'label':'5h'}]},
            {'provider':'another-google-provider','windows':[{'remainingPercent':99,'label':'Month'}]}
        ]}})
        self.assertEqual(data['gemini']['first']['remaining'],65)
        self.assertEqual(data['gemini']['first']['label'],'MONTH')
        self.assertEqual(data['gemini']['second'],{})
        self.assertEqual(data['openai']['first']['remaining'],82)
        self.assertEqual(r.parse_openclaw_usage({'usage':{'providers':[{'provider':'google','windows':[{'usedPercent':0,'label':'Week'}]}]}})['gemini']['first'],{})
    def test_google_published_allowance_label(self):
        now=1_700_000_000
        d={'usage':{'providers':[
            {'provider':'google','windows':[{'label':'Monthly allowance','usedPercent':27.4,'resetAt':1_700_002_143_000}]},
            {'provider':'google-gemini-cli','windows':[{'label':'Monthly allowance','usedPercent':0}]}
        ]}}
        usage=r.parse_openclaw_usage(d)
        self.assertEqual(r.wire({'gemini':(now,usage['gemini'])},now)['gemini'],{
            'first':{'remaining':73,'label':'MONTH','resetIn':2143},'second':{}
        })

    def test_google_helper_stays_opt_in_and_sanitizes_output(self):
        with patch.object(r,'command') as cmd:
            self.assertEqual(r.google_monthly_helper({}),{})
            self.assertEqual(r.google_monthly_helper({'google_usage_command':['relative-checker']}),{})
            cmd.assert_not_called()
            cmd.return_value={'present':True,'available':True,'remainingPercent':48.7,
                              'resetAt':'2030-01-01T08:00:00Z','extra_private_data':'not forwarded'}
            result=r.google_monthly_helper({'google_usage_command':['/usr/bin/true']})
            cmd.assert_called_once_with(['/usr/bin/true'],timeout=50)
            self.assertEqual(result['first']['remaining'],49)
            self.assertEqual(result['first']['label'],'MONTH')
            self.assertEqual(result['second'],{})
            self.assertNotIn('extra_private_data',json.dumps(result))
            cmd.return_value={'present':True,'available':False,'remainingPercent':48.7}
            self.assertEqual(r.google_monthly_helper({'google_usage_command':['/usr/bin/true']}),{})

    def test_http(self):
        with socket.socket() as s:
            s.bind(('127.0.0.1',0));port=s.getsockname()[1]
        p=multiprocessing.get_context('spawn').Process(target=fixture,args=(port,SAMPLE))
        p.start()
        try:
            url=f'http://127.0.0.1:{port}/v1/quota'
            for _ in range(30):
                try:
                    with socket.create_connection(('127.0.0.1',port),timeout=.1):break
                except OSError:time.sleep(.05)
            with self.assertRaises(HTTPError) as error:
                urlopen(url,timeout=2)
            self.assertEqual(error.exception.code,401)
            with urlopen(Request(url,headers={'Authorization':'Bearer '+SAMPLE}),timeout=2) as response:
                valid=json.load(response)
            self.assertEqual(valid['openai']['first']['remaining'],55)
            self.assertEqual(valid['claude']['first'],{})
        finally:
            p.terminate();p.join(3)
if __name__=='__main__':unittest.main()
