// This module has no external calls. Every request runs inside one transactionSync.
export class Refused extends Error {}
export function check(condition, code="Invalid") {
  if(!condition) throw new Refused(code);
}
export function steamID(id) {
  check(/^[0-9]{17}$/.test(id) && BigInt(id)>76561197960265728n && BigInt(id)<76561197960265728n+2n**32n);
  return id;
}
const empty="000000";
const day=86400;
const decisions=new Map([["withdraw","withdrawn"],["decline","declined"],["accept","accepted"],["counter","countered"]]);

export class Ledger {
  constructor(sql,event) {
    check(event.id && Number.isSafeInteger(event.credits) && event.credits>=0 && event.credits<=1000000);
    check(event.sales.length===6 && event.sales.every(([a,b,p])=>
      [a,b,p].every(Number.isSafeInteger) && a>=0 && b>a && p>0 && p<=1000000));
    this.event=event;
    this.sql=sql;
    sql.exec(`
      CREATE TABLE IF NOT EXISTS sessions(token TEXT PRIMARY KEY,owner TEXT,expires INTEGER);
      CREATE INDEX IF NOT EXISTS expiry ON sessions(expires);
      CREATE TABLE IF NOT EXISTS tickets(hash TEXT PRIMARY KEY,expires INTEGER);
      CREATE INDEX IF NOT EXISTS stale ON tickets(expires);
      CREATE TABLE IF NOT EXISTS users(id TEXT PRIMARY KEY, purchases INTEGER DEFAULT 0,trades INTEGER DEFAULT 0);
      CREATE TABLE IF NOT EXISTS credits(owner TEXT,event TEXT,remaining INTEGER CHECK(remaining>=0),PRIMARY KEY(owner,event));
      CREATE TABLE IF NOT EXISTS balances(owner TEXT,pin INTEGER,qty INTEGER CHECK(qty>=0),PRIMARY KEY(owner,pin));
      CREATE TABLE IF NOT EXISTS friends(owner TEXT,peer TEXT,PRIMARY KEY(owner,peer));
      CREATE INDEX IF NOT EXISTS shared ON friends(peer,owner);
      CREATE TABLE IF NOT EXISTS offers(id INTEGER PRIMARY KEY,sender TEXT,recipient TEXT,
          give TEXT,want TEXT,status TEXT,expires INTEGER,changed INTEGER);
      CREATE INDEX IF NOT EXISTS outgoing ON offers(sender,status,changed);
      CREATE INDEX IF NOT EXISTS incoming ON offers(recipient,status,changed);
      CREATE INDEX IF NOT EXISTS deadline ON offers(status,expires);
      CREATE TABLE IF NOT EXISTS receipts(owner TEXT,request TEXT,command TEXT,result TEXT,PRIMARY KEY(owner,request));
    `);
  }
  rows(...args) { return this.sql.exec(...args).toArray(); }
  one(...args) { return this.rows(...args)[0]; }
  run({owner,ticketHash,tokenHash,body},now) {
    if(ticketHash) {
      this.sql.exec("DELETE FROM sessions WHERE expires<=?",now);
      this.sql.exec("DELETE FROM tickets WHERE expires<=?",now);
      check(!this.one("SELECT 1 FROM tickets WHERE hash=?",ticketHash),"Denied");
      this.sql.exec("INSERT INTO tickets VALUES(?,?)",ticketHash,now+day);
      this.sql.exec("INSERT INTO sessions VALUES(?,?,?)",tokenHash,owner,now+day);
      this.sql.exec("INSERT OR IGNORE INTO users(id) VALUES(?)",owner);
      return "OK";
    }
    const session=this.one("SELECT owner FROM sessions WHERE token=? AND expires>?",tokenHash,now);
    check(session,"SignIn");
    owner=session.owner;
    if(body==="logout") {
      this.sql.exec("DELETE FROM sessions WHERE token=?",tokenHash);
      return "SignedOut";
    }
    const [key,op,...args]=body.split(" ");
    const command=body.slice(key.length+1);
    const {id,credits}=this.event;
    if(!this.one("SELECT 1 FROM credits WHERE owner=? AND event=?",owner,id))
      this.sql.exec("INSERT INTO credits VALUES(?,?,?)",owner,id,credits);
    // Expire just this user's mail, including incoming reservations.
    this.sql.exec("UPDATE offers SET status='expired',changed=? WHERE status='open' AND expires<=? AND (sender=? OR recipient=?)",now,now,owner,owner);
    if(op==="board") {
      check(args.length===1);
      return this.view(owner,args[0],now);
    }
    check(/^[a-f0-9]{32}$/.test(key));
    const receipt=this.one("SELECT command,result FROM receipts WHERE owner=? AND request=?",owner,key);
    if(receipt) {
      check(receipt.command===command,"Conflict");
      return receipt.result;
    }
    const result=this.change(owner,op,args,now);
    this.sql.exec("INSERT INTO receipts VALUES(?,?,?,?)",owner,key,command,result);
    return result;
  }
  inventory(owner,now) {
    const qty=Array(6).fill(0);
    for(const r of this.rows("SELECT pin,qty FROM balances WHERE owner=?",owner)) qty[r.pin]=r.qty;
    const free=qty.map(n=>Math.max(n-1,0));
    for(const r of this.rows("SELECT give FROM offers WHERE sender=? AND status='open' AND expires>?",owner,now))
      for(let i=0;i<6;i++) free[i]-=Number(r.give[i]);
    return {qty,free};
  }
  sharing(a,b) {
    let flags=0;
    for(const row of this.rows("SELECT owner FROM friends WHERE (owner=? AND peer=?) OR (owner=? AND peer=?)",a,b,b,a))
      flags |= row.owner===a ? 1 : 2;
    return flags;
  }
  transfer(owner,give,take) {
    for(let pin=0;pin<6;pin++) {
      const delta=Number(take[pin])-Number(give[pin]);
      if(delta>0) this.sql.exec("INSERT INTO balances VALUES(?,?,?) ON CONFLICT(owner,pin) DO UPDATE SET qty=qty+excluded.qty",owner,pin,delta);
      if(delta<0) this.sql.exec("UPDATE balances SET qty=qty+? WHERE owner=? AND pin=?",delta,owner,pin);
    }
  }
  fits(owner,selected,now) {
    check(this.inventory(owner,now).free.every((n,i)=>n>=Number(selected[i])),"Short");
  }
  change(owner,op,args,now) {
    if(op==="buy") {
      check(args.length===1 && /^[0-5]$/.test(args[0]));
      const pin=Number(args[0]);
      const [start,end,price]=this.event.sales[pin];
      check(start<=now && now<end,"Closed");
      check(this.sql.exec("UPDATE credits SET remaining=remaining-? WHERE owner=? AND event=? AND remaining>=?",
        price,owner,this.event.id,price).rowsWritten===1,"Funds");
      this.transfer(owner,empty,empty.slice(0,pin)+"1"+empty.slice(pin+1));
      this.sql.exec("UPDATE users SET purchases=purchases+1 WHERE id=?",owner);
      return "Purchased";
    }
    if(op==="share" || op==="unshare") {
      check(args.length===1 && steamID(args[0])!==owner);
      const peer=args[0];
      if(op==="unshare") {
        this.sql.exec("DELETE FROM friends WHERE owner=? AND peer=?",owner,peer);
        this.sql.exec(`UPDATE offers SET status='withdrawn',changed=? WHERE status='open'
          AND ((sender=? AND recipient=?) OR (sender=? AND recipient=?))`,now,owner,peer,peer,owner);
        return "Removed";
      }
      this.sql.exec("INSERT OR IGNORE INTO friends VALUES(?,?)",owner,peer);
      return this.sharing(owner,peer)===3 ? "Linked" : "Waiting";
    }
    if(decisions.has(op)) {
      check(args.length===(op==="counter"?3:1));
      const id=args.shift();
      check(/^[0-9]{1,18}$/.test(id));
      const old=this.one("SELECT * FROM offers WHERE id=? AND status='open'",id);
      check(old,"Stale");
      const {sender:a,recipient:b,give,want}=old;
      check(owner===(op==="withdraw"?a:b),"Denied");
      // Release the old reservation before checking its replacement. Any failure rolls back.
      this.sql.exec("UPDATE offers SET status=?,changed=? WHERE id=?",decisions.get(op),now,id);
      if(op==="withdraw") return "Withdrawn";
      if(op==="decline") return "Declined";
      check(this.sharing(a,b)===3,"Private");
      if(op==="accept") {
        this.fits(a,give,now);
        this.fits(b,want,now);
        this.transfer(a,give,want);
        this.transfer(b,want,give);
        this.sql.exec("UPDATE users SET trades=trades+1 WHERE id IN (?,?)",a,b);
        return "Traded";
      }
      args.unshift(a);
    }
    check((op==="offer" || op==="counter") && args.length===3);
    const [peer,give,want]=args;
    check(steamID(peer)!==owner && this.sharing(owner,peer)===3,"Private");
    check([give,want].every(s=>/^[0-9]{6}$/.test(s) && s!==empty));
    check([...give].every((n,i)=>n==="0" || want[i]==="0"));
    this.fits(owner,give,now);
    this.fits(peer,want,now);
    for(const who of [owner,peer])
      check(this.one("SELECT count(*) AS n FROM offers WHERE status='open' AND expires>? AND (sender=? OR recipient=?)",now,who,who).n<24,"Full");
    this.sql.exec("INSERT INTO offers VALUES(NULL,?,?,?,?,'open',?,?)",owner,peer,give,want,now+7*day,now);
    return op==="offer"?"Sent":"Countered";
  }
  view(owner,peer,now) {
    const {qty,free}=this.inventory(owner,now);
    let flags=0;
    if(peer!=="0") {
      check(steamID(peer)!==owner);
      flags=this.sharing(owner,peer);
    }
    const other=flags===3 ? this.inventory(peer,now).free : Array(6).fill(0);
    const {remaining}=this.one("SELECT remaining FROM credits WHERE owner=? AND event=?",owner,this.event.id);
    const {purchases,trades}=this.one("SELECT purchases,trades FROM users WHERE id=?",owner);
    const price=this.event.sales.map(([a,b,p])=>now>=a && now<b?p:0);
    const times=this.event.sales.map(([a,b])=>Math.max(0,(now<a?a:b)-now));
    const lines=[["Board",owner,peer,flags,remaining,trades,purchases,...qty,...free,...other,...price,...times]];
    for(const r of this.rows(`SELECT * FROM offers WHERE sender=? OR recipient=?
        ORDER BY status='open' DESC, changed DESC,id DESC LIMIT 36`,owner,owner)) {
      const sent=r.sender===owner;
      lines.push([r.id,sent?r.recipient:r.sender,Number(sent),r.status,sent?r.give:r.want,sent?r.want:r.give]);
    }
    for(const r of this.rows(`SELECT owner FROM friends WHERE peer=? AND NOT EXISTS
        (SELECT 1 FROM friends f WHERE f.owner=? AND f.peer=friends.owner)
        ORDER BY rowid DESC LIMIT 128`,owner,owner)) lines.push(["Invite",r.owner]);
    return lines.map(row=>row.join(" ")).join("\n");
  }
}
