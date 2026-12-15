"""Initialize private relay config, or provision the already-flashed watch via USB."""
import argparse, getpass, ipaddress, json, os, re, secrets, select, sys, time
from contextlib import contextmanager
if os.name != "nt":
    import termios, tty
from pathlib import Path

from quota_relay import ALLOWED_LAN, config

def init(path):
    ip=ipaddress.ip_address(input('Relay computer LAN IPv4: ').strip())
    if not any(ip in n for n in ALLOWED_LAN): sys.exit('Use a private LAN IPv4 address.')
    network=str(ipaddress.ip_network(f'{ip}/24',strict=False))
    allow=input(f'Allowed watch IP/subnet [{network}]: ').strip() or network
    net=ipaddress.ip_network(allow)
    if net.prefixlen<24 or not any(net.subnet_of(n) for n in ALLOWED_LAN):
        sys.exit('Use a private /24 or narrower, ideally the watch IP /32.')
    path.parent.mkdir(parents=True,exist_ok=True,mode=0o700)
    with os.fdopen(os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'w') as f:
        json.dump({'bind':str(ip),'allow':[str(net)],'port':8776,'token':secrets.token_urlsafe(32),
                   'readings_file':str(path.parent.resolve()/'readings.local.json')},f)
    print('Private relay config created. Start relay/quota_relay.py next.')

@contextmanager
def serial_exchange(port):
    if os.name == 'nt':
        if not re.fullmatch(r'COM[1-9][0-9]*',port,re.IGNORECASE):
            sys.exit('Use the confirmed COM port from Device Manager.')
        try:
            import serial
        except ImportError:
            sys.exit('Windows USB setup requires pyserial: py -m pip install pyserial')
        with serial.Serial(port,115200,timeout=.2,write_timeout=2) as connection:
            time.sleep(2)
            def exchange(req,expected):
                connection.reset_input_buffer()
                connection.write(req+b'\n')
                end=time.monotonic()+4
                buf=b''
                while time.monotonic()<end:
                    buf=(buf+connection.read(512))[-2048:]
                    if expected in buf:return True
                return False
            yield exchange
        return
    if not re.fullmatch(r'/dev/(?:cu\.usbmodem|cu\.usbserial|ttyACM|ttyUSB)[0-9A-Za-z_.-]+',port):
        sys.exit('Use the confirmed USB port, not a guessed port.')
    with open(port,'r+b',buffering=0) as connection:
        fd=connection.fileno()
        tty.setraw(fd)
        speed=termios.tcgetattr(fd);speed[4]=speed[5]=termios.B115200
        termios.tcsetattr(fd,termios.TCSANOW,speed)
        def exchange(req,expected):
            termios.tcflush(fd,termios.TCIFLUSH)
            connection.write(req+b'\n')
            end=time.monotonic()+4
            buf=b''
            while time.monotonic()<end:
                if select.select([fd],[],[],.2)[0]:
                    chunk=os.read(fd,512)
                    if not chunk:return False
                    buf=(buf+chunk)[-2048:]
                    if expected in buf:return True
            return False
        yield exchange

def provision(path,port,backup=False,portable=False):
    cfg,_=config(path)
    with serial_exchange(port) as exchange:
        if not exchange(b'status',b'Maylo Portable' if portable else b'display ID DFR1221'):
            sys.exit('No matching Maylo firmware response on that port. Nothing written.')
        ssid=input(('Backup' if backup else 'Primary')+' Wi-Fi name (2.4 GHz): ').strip()
        passwd=getpass.getpass('Wi-Fi password (not displayed): ')
        if not ssid or len(ssid.encode())>32 or len(passwd.encode())>64:
            sys.exit('Invalid Wi-Fi name or password length. Nothing written.')
        if backup:
            payload={'backup':True,'ssid':ssid,'pass':passwd}
            expected=b'backup settings saved'
        else:
            payload={'setup':True,'ssid':ssid,'pass':passwd,'relay':cfg['bind'],
                     'port':cfg.get('port',8776),'token':cfg['token']}
            expected=b'settings saved'
        if portable:
            viewer=getpass.getpass('Local browser password (at least 12 characters): ')
            if not 12<=len(viewer.encode())<=64:
                sys.exit('Invalid browser password length. Nothing written.')
            payload['viewer']=viewer
        data=json.dumps(payload,ensure_ascii=False).encode()
        if not exchange(data,expected):
            sys.exit('Watch did not confirm settings. Check credentials and retry.')
        print('Watch saved settings and restarted.')

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--config',type=Path,default=Path.home()/'.config/maylo-quota/relay.json')
    m=p.add_mutually_exclusive_group(required=True)
    m.add_argument('--init',action='store_true')
    m.add_argument('--provision',metavar='/dev/cu.usbmodem…')
    m.add_argument('--portable',metavar='/dev/ttyACM…')
    m.add_argument('--backup',metavar='/dev/cu.usbmodem…')
    a=p.parse_args()
    if a.init:init(a.config)
    else:provision(a.config,a.provision or a.backup or a.portable,a.backup is not None,a.portable is not None)

if __name__=='__main__':
    main()
