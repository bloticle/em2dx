"""Serve behind HTTPS. No Steam publisher key or player passwords."""
from hashlib import sha256
import json
from pathlib import Path
import os
import re
import secrets
from urllib.parse import urlencode, urlsplit
from urllib.request import urlopen
from urllib.error import URLError
import sqlite3
from inventory import Store, Refused, identity, require

STEAM = "https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/"
APP_ID = 245300


def digest(text):
    return sha256(text.encode()).hexdigest()


def verify_steam(ticket, key):
    query=urlencode(dict(key=key,appid=APP_ID,ticket=ticket,identity="em2dx.pins.v1"))
    with urlopen(STEAM+"?"+query,timeout=8) as response:
        params=json.load(response)["response"].get("params",{})
    require(isinstance(params,dict) and params.get("result")=="OK","Denied")
    return identity(str(params["steamid"]))


class App:
    def __init__(self,store,origin):
        self.store=store
        origin=origin.rstrip("/")
        url=urlsplit(origin)
        require(url.scheme=="https" and url.hostname and not url.username and origin=="https://"+url.netloc
                or origin.startswith("http://127.0.0.1:") and url.port and origin==f"http://127.0.0.1:{url.port}")
        self.origin=origin

    def login(self, owner, ticket):
        require(re.fullmatch("[0-9a-f]{2,5120}",ticket) and len(ticket)%2==0)
        key=os.environ.get("STEAM_WEB_API_KEY")
        require(key,"NoKey")
        require(verify_steam(ticket,key)==identity(owner),"WrongAccount")
        token=secrets.token_hex(32)
        now=int(self.store.clock())
        with self.store.tx() as db:
            db.execute("DELETE FROM sessions WHERE expires<=?",(now,))
            db.execute("DELETE FROM used_tickets WHERE expires<=?",(now,))
            require(db.execute("INSERT OR IGNORE INTO used_tickets VALUES(?,?)",
                               (digest(ticket),now+86400)).rowcount,"Denied")
            self.store.register(db,owner)
            db.execute("INSERT INTO sessions VALUES(?,?,?)",(digest(token),owner,now+86400))
        return "Session "+token

    def api(self, auth, text):
        if text.startswith("ticket "):
            _,who,ticket=text.split(" ")
            return self.login(who,ticket)
        require(auth.startswith("Bearer "),"SignIn")
        with self.store.tx() as db:
            row=db.execute("SELECT owner FROM sessions WHERE token=? AND expires>?",
                           (digest(auth[7:]),int(self.store.clock()))).fetchone()
            require(row,"SignIn")
            if text=="logout":
                db.execute("DELETE FROM sessions WHERE token=?",(digest(auth[7:]),))
                return "SignedOut"
        request,cmd=text.split(" ",1)
        return self.store.run(row[0],request,cmd)

    def __call__(self,e,start):
        status="200 OK"
        typ="text/plain"
        headers=[("Cache-Control","no-store"),("Referrer-Policy","no-referrer"),("X-Content-Type-Options","nosniff"),
                 ("Content-Security-Policy","default-src 'none'; frame-ancestors 'none'; base-uri 'none'; style-src 'unsafe-inline'")]
        try:
            path=e["REQUEST_METHOD"],e["PATH_INFO"]
            n=int(e.get("CONTENT_LENGTH") or 0)
            require(0<=n<=5500 and len(e["QUERY_STRING"])<=8192)
            body=e["wsgi.input"].read(n).decode("ascii") if n else ""
            if path==("POST","/v1"):
                text=self.api(e.get("HTTP_AUTHORIZATION",""),body)
            else:
                status="404 Not Found"
                text="Not found"
        except Refused as ex:
            text="Error "+str(ex)
        except (KeyError,ValueError,TypeError,AttributeError):
            text="Error Invalid"
        except (URLError,OSError,sqlite3.Error):
            text="Error Unavailable"
        payload=text.encode()
        start(status,headers+[("Content-Type",typ+"; charset=utf-8"),("Content-Length",str(len(payload)))])
        return [payload]


if __name__=="__main__":
    from waitress import serve
    if not os.environ.get("STEAM_WEB_API_KEY"):
        raise SystemExit("Provide STEAM_WEB_API_KEY in the server environment.")
    root=Path(__file__).parent
    service=App(Store(os.environ.get("PIN_DB",root/"inventory.sqlite3"),
                      json.loads(Path(os.environ.get("PIN_EVENT",root/"event.json")).read_text())),
                os.environ.get("PIN_ORIGIN","http://127.0.0.1:8771"))
    serve(service,host="127.0.0.1",port=int(os.environ.get("PIN_PORT","8771")),
          max_request_body_size=6144,max_request_header_size=16384)
