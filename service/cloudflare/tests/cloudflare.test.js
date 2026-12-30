import test from "node:test";
import assert from "node:assert/strict";
import { build } from "esbuild";
import { Miniflare } from "miniflare";
import { mkdtemp,rm } from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { promisify } from "node:util";
import { execFile } from "node:child_process";
import { randomBytes } from "node:crypto";

const A="76561197960265730", B="76561197960265731", C="76561197960265732";
const users={aabb:A,ccdd:B,eeff:C};
const key=()=>randomBytes(16).toString("hex");
const boot=async (dir,opts={})=>{
  const built=await build({entryPoints:["worker.js"],bundle:true,format:"esm",external:["cloudflare:workers"],write:false,
    plugins:[{name:"schedule",setup(api){
      api.onLoad({filter:/event\.json$/},()=>({loader:"json",contents:JSON.stringify({
        id:"test",credits:6,sales:Array(6).fill(opts.closed?[1,2,1]:[1,4000000000,1])})}));
    }}]});
  const runtime=new Miniflare({
    durableObjectsPersist:dir, modules:true, script:built.outputFiles[0].text,compatibilityDate:"2026-05-01",
    durableObjects:{PINS:{className:"PinVault",useSQLite:true}},
    bindings:opts.noKey?{}:{STEAM_WEB_API_KEY:"mock"},
    ratelimits:{LOGIN_LIMIT:{namespace_id:"2453001",simple:{limit:15,period:60}},
      COMMAND_LIMIT:{namespace_id:"2453002",simple:{limit:120,period:60}}},
    outboundService:async request=>{
      const u=new URL(request.url);
      assert.equal(u.origin+u.pathname,"https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/");
      assert.equal(request.headers.get("x-webapi-key"),"mock");
      assert.equal(u.searchParams.get("appid"),"245300");
      assert.equal(u.searchParams.get("identity"),"em2dx.pins.v1");
      const id=users[u.searchParams.get("ticket")];
      return new Response(id?'{"response":{"params":{"result":"OK","steamid":'+id+'}}}':'{"response":{"error":{}}}');
    }
  });
  await runtime.ready;
  return runtime;
};
async function fixture(t,opts={}) {
  const dir=await mkdtemp(path.join(os.tmpdir(),"em2dx-cf-"));
  const f={dir};
  t.after(async()=>{await f.mf?.dispose();await rm(dir,{recursive:true,force:true});});
  f.restart=async opts=>{await f.mf?.dispose();f.mf=await boot(dir,opts);};
  await f.restart(opts);
  f.api=async(body,token="")=>(await f.mf.dispatchFetch("https://local.test/v1",{
    method:"POST",body,headers:token?{Authorization:"Bearer "+token}:{}})).text();
  f.sign=async(id,ticket)=>{
    const s=await f.api("ticket "+id+" "+ticket);
    assert.match(s,/^Session [0-9a-f]{64}$/);
    const token=s.slice(8);
    return (cmd,nonce=key())=>f.api(nonce+" "+cmd,token);
  };
  return f;
}

test("no key never exposes an inventory",async t=>{
  const f=await fixture(t,{noKey:true});
  assert.equal(await f.api("ticket "+A+" aabb"),"Error NoKey");
});
test("Steam identity, replay and revocation",async t=>{
  const f=await fixture(t);
  assert.equal(await f.api("- board 0"),"Error SignIn");
  assert.equal(await f.api("ticket "+A+" dddd"),"Error Denied");
  assert.equal(await f.api("ticket "+B+" aabb"),"Error WrongAccount");
  const a=await f.sign(A,"aabb");
  assert.equal(await f.api("ticket "+A+" aabb"),"Error Denied");
  const token=(await f.api("ticket "+B+" ccdd")).slice(8);
  assert.equal(await f.api("logout",token),"SignedOut");
  assert.equal(await f.api("- board 0",token),"Error SignIn");
  assert.match(await a("board 0"),/^Board /);
});
test("reserves spares, rollback on bad counter, offline trade after redeploy, cutoff",async t=>{
  const f=await fixture(t);
  const a=await f.sign(A,"aabb"),b=await f.sign(B,"ccdd"),c=await f.sign(C,"eeff");
  const id=key();
  assert.equal(await a("buy 0",id),"Purchased");
  assert.equal(await a("buy 1",id),"Error Conflict");
  for(let i=0;i<2;i++) {
    assert.equal(await a("buy 0"),"Purchased");
    assert.equal(await b("buy 1"),"Purchased");
  }
  assert.equal(await a("share "+B),"Waiting");
  assert.match(await b("board 0"),/Invite /);
  assert.equal(await a("offer "+B+" 200000 010000"),"Error Private");
  assert.equal(await b("share "+A),"Linked");
  assert.equal(await a("offer "+B+" 200000 010000"),"Sent");
  assert.equal(await a("offer "+B+" 100000 010000"),"Error Short");
  assert.equal(await b("counter 1 020000 100000"),"Error Short");
  assert.equal(await c("accept 1"),"Error Denied");
  await f.restart({closed:true});
  assert.equal(await a("buy 0",id),"Purchased");
  assert.equal(await a("buy 0"),"Error Closed");
  const k=key();
  assert.equal(await b("accept 1",k),"Traded");
  assert.equal(await b("accept 1",k),"Traded");
  assert.equal(await b("accept 1"),"Error Stale");
  assert.deepEqual((await a("board 0")).split(" ").slice(4,9),["3","1","3","1","1"]);
  assert.deepEqual((await b("board 0")).split(" ").slice(7,9),["2","1"]);
});
test("counter and competing acceptance/withdrawal",async t=>{
  const f=await fixture(t);
  const a=await f.sign(A,"aabb"),b=await f.sign(B,"ccdd");
  await a("share "+B);await b("share "+A);
  for(let i=0;i<3;i++){await a("buy 0");await b("buy 1");}
  assert.equal(await a("offer "+B+" 200000 010000"),"Sent");
  assert.equal(await b("counter 1 010000 100000"),"Countered");
  assert.equal(await b("accept 1"),"Error Stale");
  const results=await Promise.all([a("accept 2"),b("withdraw 2")]);
  assert.equal(results.filter(x=>x==="Error Stale").length,1);
  assert.ok(results.includes("Traded") || results.includes("Withdrawn"));
  assert.equal(await a("offer "+B+" 100000 010000"),"Sent");
  assert.equal(await b("unshare "+A),"Removed");
  assert.equal(await b("accept 3"),"Error Stale");
});
import { createServer } from "node:http";
import { once } from "node:events";
import { existsSync } from "node:fs";
const exe=path.resolve("../../build-x86/tests/Release/em2dx_pin_service_test.exe");
test("Windows game client retries a lost purchase reply against workerd", {skip:!existsSync(exe)}, async t=>{
  const f=await fixture(t);
  let lost=false;
  const proxy=createServer(async(req,res)=>{
    let body="";
    for await (const part of req) body+=part;
    const reply=await f.api(body,req.headers.authorization?.slice(7));
    if(!lost && reply==="Purchased"){
      lost=true;res.end("");return;
    }
    res.end(reply);
  }).listen(0,"127.0.0.1");
  t.after(()=>proxy.close());
  await once(proxy,"listening");
  const result=await promisify(execFile)(exe,[String(proxy.address().port)],{
    env:{...process.env,LOCALAPPDATA:f.dir,EM2DX_PIN_TEST:"1"},timeout:45000,windowsHide:true});
  assert.match(result.stdout,/acceptance passed/);
  assert.ok(lost);
});
