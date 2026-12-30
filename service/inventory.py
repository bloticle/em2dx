"""EM2DX event pins. Every write holds one SQLite transaction across both accounts."""
from contextlib import contextmanager
import json
from pathlib import Path
import sqlite3
import time

ZERO = "000000"
LIFETIME = 7 * 86400

class Refused(Exception):
    pass


def require(ok, reason="Invalid"):
    if not ok:
        raise Refused(reason)


def identity(s):
    require(s.isascii() and s.isdigit() and len(s)==17 and
            76561197960265728 < int(s) < 76561197960265728 + 2**32)
    return s


def basket(s):
    require(len(s)==6 and s.isascii() and s.isdigit() and s!=ZERO)
    return s


class Store:
    def __init__(self, path, event, clock=time.time):
        self.path, self.clock = path, clock
        self.event = event["id"]
        self.credit = event["credits"]
        self.sales = event["sales"]
        require(isinstance(self.event,str) and self.event and type(self.credit)==int
                and 0<=self.credit<=1000000 and len(self.sales)==6)
        for start,end,cost in self.sales:
            require(all(type(x)==int for x in (start,end,cost)) and 0<=start<end and 0<cost<=1000000)
        with self.tx() as db:
            db.executescript("""
            CREATE TABLE IF NOT EXISTS users(id TEXT PRIMARY KEY);
            CREATE TABLE IF NOT EXISTS balances(owner TEXT, pin INTEGER, qty INTEGER CHECK(qty>=0),
                PRIMARY KEY(owner,pin));
            CREATE TABLE IF NOT EXISTS credits(owner TEXT, event TEXT, left INTEGER CHECK(left>=0),
                PRIMARY KEY(owner,event));
            CREATE TABLE IF NOT EXISTS friends(owner TEXT, peer TEXT, PRIMARY KEY(owner,peer));
            CREATE TABLE IF NOT EXISTS offers(id INTEGER PRIMARY KEY, sender TEXT, recipient TEXT,
                give TEXT, want TEXT, status TEXT, expires INTEGER, changed INTEGER);
            CREATE INDEX IF NOT EXISTS outgoing ON offers(sender,status);
            CREATE INDEX IF NOT EXISTS incoming ON offers(recipient,status);
            CREATE INDEX IF NOT EXISTS deadline ON offers(status,expires);
            CREATE TABLE IF NOT EXISTS receipts(owner TEXT, request TEXT, command TEXT, result TEXT,
                PRIMARY KEY(owner, request));
            CREATE TABLE IF NOT EXISTS used_tickets(hash TEXT PRIMARY KEY, expires INTEGER);
            CREATE INDEX IF NOT EXISTS shared_with ON friends(peer,owner);
            CREATE TABLE IF NOT EXISTS sessions(token TEXT PRIMARY KEY, owner TEXT, expires INTEGER);
            """)

    @contextmanager
    def tx(self):
        db = sqlite3.connect(self.path, timeout=5)
        db.row_factory = sqlite3.Row
        try:
            with db:
                db.execute("BEGIN IMMEDIATE")
                yield db
        finally:
            db.close()

    def register(self, db, owner):
        db.execute("INSERT OR IGNORE INTO users VALUES(?)",(identity(owner),))
        db.execute("INSERT OR IGNORE INTO credits VALUES(?,?,?)",(owner,self.event,self.credit))

    @staticmethod
    def inventory(db, owner):
        qty = [0]*6
        for pin,count in db.execute("SELECT pin,qty FROM balances WHERE owner=?",(owner,)):
            qty[pin]=count
        # Reservations are the live offers themselves. Closing an offer frees them.
        available = [max(0,v-1) for v in qty]
        for (items,) in db.execute("SELECT give FROM offers WHERE sender=? AND status='open'",(owner,)):
            for i,n in enumerate(items):
                available[i]-=int(n)
        return qty,available

    @staticmethod
    def linked(db, a, b):
        return db.execute("SELECT count(*) FROM friends WHERE (owner=? AND peer=?) OR (owner=? AND peer=?)",
                          (a,b,b,a)).fetchone()[0]==2

    @staticmethod
    def fits(db, owner, items):
        return all(int(n)<=v for n,v in zip(items,Store.inventory(db,owner)[1]))

    @staticmethod
    def transfer(db, owner, give, take):
        for i,(g,t) in enumerate(zip(give,take)):
            delta=int(t)-int(g)
            if delta:
                db.execute("INSERT OR IGNORE INTO balances VALUES(?,?,0)",(owner,i))
                db.execute("UPDATE balances SET qty=qty+? WHERE owner=? AND pin=?",(delta,owner,i))

    def run(self, owner, request, command):
        fields=command.split()
        require(fields)
        op,*args=fields
        with self.tx() as db:
            self.register(db,owner)
            now=int(self.clock())
            db.execute("UPDATE offers SET status='expired',changed=? WHERE status='open' AND expires<=?",(now,now))
            if op=="board":
                require(len(args)==1)
                return self.view(db,owner,args[0],now)
            require(len(request)==32 and all(c in '0123456789abcdef' for c in request))
            row=db.execute("SELECT command,result FROM receipts WHERE owner=? AND request=?",(owner,request)).fetchone()
            if row:
                require(row[0]==command,"Conflict")
                return row[1]
            result=self.change(db,owner,op,args,now)
            db.execute("INSERT INTO receipts VALUES(?,?,?,?)",(owner,request,command,result))
            return result

    def change(self, db, owner, op, args, now):
        if op=="buy":
            require(len(args)==1 and args[0] in list("012345"))
            pin=int(args[0])
            start,end,price=self.sales[pin]
            require(start<=now<end,"Closed")
            require(db.execute("UPDATE credits SET left=left-? WHERE owner=? AND event=? AND left>=?",
                               (price,owner,self.event,price)).rowcount,"Funds")
            self.transfer(db,owner,ZERO,ZERO[:pin]+"1"+ZERO[pin+1:])
            return "Purchased"
        if op in ("share","unshare"):
            require(len(args)==1 and identity(args[0])!=owner)
            peer=args[0]
            if op=="unshare":
                db.execute("DELETE FROM friends WHERE owner=? AND peer=?",(owner,peer))
                db.execute("""UPDATE offers SET status='withdrawn',changed=? WHERE status='open' AND
                              ((sender=? AND recipient=?) OR (recipient=? AND sender=?))""",(now,owner,peer,peer,owner))
                return "Removed"
            db.execute("INSERT OR IGNORE INTO friends VALUES(?,?)",(owner,peer))
            return "Linked" if self.linked(db,owner,peer) else "Waiting"
        old=None
        if op in ("accept","decline","withdraw","counter"):
            require(len(args)==(3 if op=="counter" else 1))
            number=args.pop(0)
            require(number.isascii() and number.isdigit() and len(number)<=18)
            old=db.execute("SELECT * FROM offers WHERE id=?",(number,)).fetchone()
            require(old and old["status"]=="open","Stale")
            a,b=old["sender"],old["recipient"]
            require(owner==(a if op=="withdraw" else b),"Denied")
            db.execute("UPDATE offers SET status=?,changed=? WHERE id=?",
                       (dict(accept="accepted",withdraw="withdrawn",decline="declined",counter="countered")[op],now,number))
            if op=="withdraw": return "Withdrawn"
            if op=="decline": return "Declined"
            require(self.linked(db,a,b),"Private")
            if op=="accept":
                give,want=old["give"],old["want"]
                require(self.fits(db,a,give) and self.fits(db,b,want),"Short")
                self.transfer(db,a,give,want)
                self.transfer(db,b,want,give)
                return "Traded"
            args.insert(0,a)
        require(op in ("offer","counter") and len(args)==3)
        peer,give,want=args
        require(identity(peer)!=owner and self.linked(db,owner,peer),"Private")
        require(all(x=="0" or y=="0" for x,y in zip(basket(give),basket(want))))
        require(self.fits(db,owner,give) and self.fits(db,peer,want),"Short")
        for who in (owner,peer):
            require(db.execute("SELECT count(*) FROM offers WHERE (sender=? OR recipient=?) AND status='open'",
                               (who,who)).fetchone()[0]<24,"Full")
        db.execute("INSERT INTO offers VALUES(NULL,?,?,?,?,'open',?,?)",(owner,peer,give,want,now+LIFETIME,now))
        return "Countered" if old else "Sent"

    def view(self,db,owner,peer,now):
        qty,free=self.inventory(db,owner)
        flags=0
        other=[0]*6
        if peer!="0":
            require(identity(peer)!=owner)
            for (who,) in db.execute("SELECT owner FROM friends WHERE (owner=? AND peer=?) OR (owner=? AND peer=?)",
                                     (owner,peer,peer,owner)):
                flags|=1 if who==owner else 2
            if flags==3: other=self.inventory(db,peer)[1]
        left=db.execute("SELECT left FROM credits WHERE owner=? AND event=?",(owner,self.event)).fetchone()[0]
        prices=[p if start<=now<end else 0 for start,end,p in self.sales]
        times=[start-now if now<start else end-now if now<end else 0 for start,end,p in self.sales]
        bought=db.execute("SELECT count(*) FROM receipts WHERE owner=? AND result='Purchased'",(owner,)).fetchone()[0]
        trades=db.execute("SELECT count(*) FROM offers WHERE (sender=? OR recipient=?) AND status='accepted'",(owner,owner)).fetchone()[0]
        def line(*values): return " ".join(map(str,values))
        lines=[line("Board",owner,peer,flags,left,trades,bought,*qty,*free,*other,*prices,*times)]
        for r in db.execute("""SELECT * FROM offers WHERE sender=? OR recipient=?
                       ORDER BY status='open' DESC, changed DESC,id DESC LIMIT 36""",(owner,owner)):
            sent=r["sender"]==owner
            lines.append(line(r["id"],r["recipient"] if sent else r["sender"],int(sent),r["status"],
                              r["give"] if sent else r["want"],r["want"] if sent else r["give"]))
        # Only show unilateral invitations. Clients intersect these with local Steam friends.
        for row in db.execute("""SELECT owner FROM friends WHERE peer=? AND NOT EXISTS
                (SELECT 1 FROM friends f WHERE f.owner=? AND f.peer=friends.owner)
                ORDER BY rowid DESC LIMIT 128""",(owner,owner)):
            lines.append(line("Invite",row[0]))
        return "\n".join(lines)
