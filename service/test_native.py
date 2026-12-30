"""Loopback integration with two temporary DPAPI journals. No Steam calls."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread
from unittest.mock import patch
from wsgiref.simple_server import make_server
from inventory import Store
from server import App

with TemporaryDirectory() as folder:
    event=dict(id="test",credits=6,sales=[[1,4000000000,1]]*6)
    app=App(Store(Path(folder)/"test.db",event),"http://127.0.0.1:8771")
    def verify(ticket,key):
        return {"aabb":"76561197960265730","ccdd":"76561197960265731"}[ticket]
    dropped=[]
    def flaky(environ,start):
        # Lose the first committed purchase after SQLite has committed it.
        reply=app(environ,start)
        if not dropped and reply==[b"Purchased"]:
            dropped.append(True)
            return [b""]
        return reply
    with make_server("127.0.0.1",0,flaky) as server, patch("server.verify_steam",verify), patch.dict(os.environ,STEAM_WEB_API_KEY="fixture"):
        Thread(target=server.serve_forever,daemon=True).start()
        try:
            subprocess.run([sys.argv[1],str(server.server_port)],check=True,timeout=45,
                env=dict(os.environ,LOCALAPPDATA=folder,EM2DX_PIN_TEST="1"))
        finally:
            server.shutdown()
