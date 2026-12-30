import { DurableObject } from "cloudflare:workers";
import event from "../event.json";
import { Ledger, Refused, check, steamID } from "./ledger.js";

const headers = { "Content-Type":"text/plain; charset=utf-8", "Cache-Control":"no-store",
  "X-Content-Type-Options":"nosniff", "Content-Security-Policy":"default-src 'none'" };
const reply = (value, status=200) => new Response(value, {headers, status});
const hex = bytes => Array.from(bytes, n=>n.toString(16).padStart(2,"0")).join("");
const digest = async s => hex(new Uint8Array(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(s))));

// One namespace for all owners. Keep the Steam network call outside the transaction.
export class PinVault extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.ledger = new Ledger(ctx.storage.sql, event);
  }
  commit(op) {
    try {
      const now = Math.floor(Date.now()/1000);
      return this.ctx.storage.transactionSync(() => this.ledger.run(op,now));
    } catch (error) {
      if (error instanceof Refused) return "Error "+error.message;
      throw error;
    }
  }
}

async function login(key, owner, ticket, vault) {
  steamID(owner);
  check(/^(?:[0-9a-f]{2}){1,2560}$/.test(ticket));
  const url = new URL("https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/");
  url.search = new URLSearchParams({appid:"245300", identity:"em2dx.pins.v1", ticket});
  const r = await fetch(url, {headers:{"x-webapi-key":key}, redirect:"manual", signal:AbortSignal.timeout(4500)});
  if(r.status===403 || r.status===401) throw new Refused("Denied");
  if(!r.ok) throw new Error("Steam unavailable");
  // Preserve 64-bit Steam IDs even when returned as unquoted JSON numbers.
  const body = JSON.parse((await r.text()).replace(/("steamid"\s*:\s*)(\d{17})(?=\s*[,}])/g,'$1"$2"'));
  const user = body?.response?.params;
  check(user?.result==="OK","Denied");
  check(user.steamid===owner,"WrongAccount");
  const token = hex(crypto.getRandomValues(new Uint8Array(32)));
  const value = await vault.commit({owner, ticketHash:await digest(ticket), tokenHash:await digest(token)});
  return value==="OK" ? "Session "+token : value;
}

async function readBody(request) {
  const size = Number(request.headers.get("content-length"));
  check(Number.isInteger(size) && size>=0 && size<=5500 && request.body);
  let s="";
  for await (const chunk of request.body) {
    check(s.length+chunk.length<=5500);
    s+=new TextDecoder("ascii").decode(chunk);
  }
  check(/^[ -~]+$/.test(s));
  return s;
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.method==="GET" && url.pathname==="/health")
      return reply(env.STEAM_WEB_API_KEY ? "EM2DX configured" : "EM2DX awaiting Steam configuration");
    if(request.method!=="POST" || url.pathname!=="/v1" || url.search)
      return reply("Not found",404);
    if(!env.STEAM_WEB_API_KEY) return reply("Error NoKey");
    try {
      const body=await readBody(request);
      const ip=request.headers.get("cf-connecting-ip") || "local";
      const vault=env.PINS.getByName("em2dx-ledger-v1");
      if(body.startsWith("ticket ")) {
        if(!(await env.LOGIN_LIMIT.limit({key:ip})).success) return reply("Error Unavailable",429);
        const parts=body.split(" ");
        check(parts.length===3);
        return reply(await login(env.STEAM_WEB_API_KEY,parts[1],parts[2],vault));
      }
      const auth=request.headers.get("Authorization")||"";
      check(/^Bearer [0-9a-f]{64}$/.test(auth),"SignIn");
      check(body.length<=128);
      if(!(await env.COMMAND_LIMIT.limit({key:ip})).success) return reply("Error Unavailable",429);
      return reply(await vault.commit({tokenHash:await digest(auth.slice(7)),body}));
    } catch (err) {
      // Never send exception details, tickets or secrets to the caller or logs.
      return err instanceof Refused ? reply("Error "+err.message) : reply("Error Unavailable",503);
    }
  }
};
