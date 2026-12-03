import test from 'node:test';
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {createHash} from 'node:crypto';
import WebSocket,{WebSocketServer} from 'ws';
import {createLiveCubeServer} from './live-cube.mjs';
const token='test-only-cube-live-token-123456789012345';
const env={OPENAI_API_KEY:'test',LUMO_LIVE_ENABLED:'1',LUMO_PILOT_TOKEN_SHA256:createHash('sha256').update(token).digest('hex')};
async function setup(t,{continuousSilence=false,delegationDelay=0,sessionMs=180000,replyMs=25000,stalledReply=false,idleCloseMs=0,peerPingMs=10000,peerTimeoutMs=25000,functionCalls=[],expressionAckMs=2500}={}){
  const provider=new WebSocketServer({host:'127.0.0.1',port:0});await once(provider,'listening');let connections=0,turns=0;const events=[];
  const audioPackets=[],providerMessages=[];
  provider.on('connection',ws=>{connections++;let initialized=false,lastAudioAt=Date.now();
    const idle=idleCloseMs?setInterval(()=>{if(Date.now()-lastAudioAt>idleCloseMs){ws.send(JSON.stringify({type:'session.closed'}));ws.close();}},20):null;
    ws.once('close',()=>clearInterval(idle));
    ws.on('message',raw=>{
    const e=JSON.parse(raw);events.push(e.type);providerMessages.push(e);
    if(e.type==='response.create'){
      ws.send(JSON.stringify({type:'session.output_audio.delta',delta:Buffer.alloc(48000,37).toString('base64')}));return;
    }
    if(e.type==='session.input_audio.append'){lastAudioAt=Date.now();audioPackets.push(Buffer.from(e.audio,'base64'));}
    if(e.type==='session.start'){assert.equal(e.session.audio.format.rate,24000);assert.equal(e.session.model,'gpt-live-1.1');assert.equal(e.session.delegation.responses.model,'gpt-6.1-terra');ws.send(JSON.stringify({type:'session.started',session:{id:'live_mock'}}));}
    if(e.type==='session.input_audio.unmute')ws.send(JSON.stringify({type:'session.input_audio.unmuted'}));
    if(e.type==='session.input_audio.mute'){
      ws.send(JSON.stringify({type:'session.input_audio.muted'}));
      if(e.event_id==='standby-mute')return;
      if(initialized){turns++;const pcm=Buffer.alloc(stalledReply?480:48000,37);
        if(functionCalls.length){
          ws.send(JSON.stringify({type:'response.event',event:{type:'response.created',response:{id:'expression_response'}}}));
          for(const item of functionCalls)ws.send(JSON.stringify({type:'response.event',event:{type:'response.output_item.done',item}}));
          ws.send(JSON.stringify({type:'response.event',event:{type:'response.completed',response:{id:'expression_response'}}}));return;
        }
        if(stalledReply)ws.send(JSON.stringify({type:'session.delegation.created',delegation:{id:'stalled',response_id:'stalled-response',target:'responses'}}));
        if(delegationDelay){ws.send(JSON.stringify({type:'session.delegation.created',delegation:{id:'delegation-test',response_id:'response-test',target:'responses'}}));ws.send(JSON.stringify({type:'response.event',delegation_id:'delegation-test',event:{type:'response.created',response:{id:'response-test'}}}));}
        ws.send(JSON.stringify({type:'session.output_audio.delta',delta:pcm.toString('base64')}));
        if(delegationDelay)setTimeout(()=>{if(ws.readyState!==WebSocket.OPEN)return;ws.send(JSON.stringify({type:'response.event',delegation_id:'delegation-test',event:{type:'response.completed',response:{id:'response-test'}}}));setTimeout(()=>{if(ws.readyState===WebSocket.OPEN)ws.send(JSON.stringify({type:'session.output_audio.delta',delta:pcm.toString('base64')}));},10);},delegationDelay);
        if(continuousSilence){let count=0;const timer=setInterval(()=>{if(++count>20||ws.readyState!==WebSocket.OPEN){clearInterval(timer);return;}ws.send(JSON.stringify({type:'session.output_audio.delta',delta:Buffer.alloc(4800).toString('base64')}));},10);ws.once('close',()=>clearInterval(timer));}
      }initialized=true;
    }
    if(e.type==='session.close'){ws.send(JSON.stringify({type:'session.closed'}));ws.close();}
  });});
  const db={active:null,released:0,activations:0,reserveStandby:async(owner,lease)=>{if(db.active)return 'busy';db.active=lease;return 'ok';},activate:async()=>{db.activations++;return 'ok';},release:async(owner,lease)=>{if(db.active===lease)db.active=null;db.released++;}};
  const logs=[];
  const server=createLiveCubeServer({env,storeFactory:()=>db,quietMs:30,sessionMs,replyMs,peerPingMs,peerTimeoutMs,expressionAckMs,log:summary=>logs.push(summary),connect:()=>new WebSocket(`ws://127.0.0.1:${provider.address().port}`)});
  await new Promise(r=>server.listen(0,'127.0.0.1',r));const clients=[];
  t.after(async()=>{for(const ws of clients)ws.terminate();for(const ws of provider.clients)ws.terminate();await new Promise(r=>server.close(r));await new Promise(r=>provider.close(r));});
  function client(auth=token,autoPong=true,expressions=false){const ws=new WebSocket(`ws://127.0.0.1:${server.address().port}/api/lumo-live-cube`,{headers:{Authorization:`Bearer ${auth}`,...(expressions?{'X-Lumo-Expressions':'1'}:{})},autoPong});clients.push(ws);const queue=[],waiters=[];
    ws.on('message',(raw,binary)=>{const value=binary?Buffer.from(raw):JSON.parse(raw);if(waiters.length)waiters.shift()(value);else queue.push(value);});ws.on('error',()=>{});
    const next=()=>queue.length?Promise.resolve(queue.shift()):new Promise((resolve,reject)=>{const timer=setTimeout(()=>reject(Error('event timeout')),3000);waiters.push(value=>{clearTimeout(timer);resolve(value);});});
    return {ws,next,queue};}
  return {client,db,events,logs,audioPackets,providerMessages,connections:()=>connections,turns:()=>turns};
}

const expressionCall=(name,id='expression-call')=>({type:'function_call',call_id:id,name:'set_face_expression',arguments:JSON.stringify({expression:name,duration_ms:8000})});
async function startQuestion(c){assert.equal((await c.next()).type,'ready');c.ws.send(JSON.stringify({type:'listen'}));assert.equal((await c.next()).type,'listening');for(let i=0;i<8;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));}
async function drainReply(c){assert.equal((await c.next()).type,'reply_start');for(;;){const e=await c.next();if(Buffer.isBuffer(e))c.ws.send(JSON.stringify({type:'credit',bytes:e.length}));else{assert.equal(e.type,'reply_end');break;}}}

for(const name of ['laugh','wonder','cry','dizzy'])test('voice expression '+name+' waits for a cube acknowledgement then continues the reply',async t=>{
  const s=await setup(t,{functionCalls:[expressionCall(name)]}),c=s.client(token,true,true);await startQuestion(c);
  const action=await c.next();assert.equal(action.type,'expression');assert.equal(action.name,name);assert.equal(action.durationMs,8000);
  assert(!s.providerMessages.some(v=>v.type==='response.create'));
  const config=s.providerMessages.find(v=>v.type==='session.start').session;
  assert(config.delegation.responses.tools.some(v=>v.name==='set_face_expression'));
  c.ws.send(JSON.stringify({type:'expression_result',id:action.id,ok:true}));await drainReply(c);
  const result=s.providerMessages.find(v=>v.type==='response.item.create');assert.equal(JSON.parse(result.item.output).status,'applied');
});

test('duplicate expression tool events apply once and request only one continuation',async t=>{
  const item=expressionCall('laugh'),s=await setup(t,{functionCalls:[item,item]}),c=s.client(token,true,true);await startQuestion(c);
  const action=await c.next();c.ws.send(JSON.stringify({type:'expression_result',id:action.id,ok:true}));await drainReply(c);
  assert.equal(s.providerMessages.filter(v=>v.type==='response.item.create').length,1);assert.equal(s.events.filter(v=>v==='response.create').length,1);
});

test('unacknowledged/rejected expressions report an error instead of claiming application',async t=>{
  for(const reject of [false,true])await t.test(reject?'rejected':'timed out',async t=>{
    const s=await setup(t,{functionCalls:[expressionCall('cry')],expressionAckMs:50}),c=s.client(token,true,true);await startQuestion(c);
    const action=await c.next();if(reject)c.ws.send(JSON.stringify({type:'expression_result',id:action.id,ok:false}));await drainReply(c);
    const result=JSON.parse(s.providerMessages.find(v=>v.type==='response.item.create').item.output);assert.equal(result.error,reject?'device_rejected':'device_timeout');assert(!result.status);
  });
});

test('legacy clients never receive expression messages or expression tools',async t=>{
  const s=await setup(t,{functionCalls:[expressionCall('dizzy')]}),c=s.client();await startQuestion(c);await drainReply(c);
  assert(!s.providerMessages.find(v=>v.type==='session.start').session.delegation.responses.tools.some(v=>v.name==='set_face_expression'));
  assert.equal(JSON.parse(s.providerMessages.find(v=>v.type==='response.item.create').item.output).error,'unsupported_tool');
});

test('cube native voice keeps one provider session across two credited PCM replies',async t=>{
  const s=await setup(t),c=s.client();assert.equal((await c.next()).type,'ready');
  for(let turn=0;turn<2;turn++){
    c.ws.send(JSON.stringify({type:'listen'}));assert.equal((await c.next()).type,'listening');
    for(let i=0;i<8;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));
    assert.equal((await c.next()).type,'reply_start');let bytes=0;
    for(;;){const e=await c.next();if(Buffer.isBuffer(e)){assert(e.length<=960&&e.length%2===0);bytes+=e.length;c.ws.send(JSON.stringify({type:'credit',bytes:e.length}));}else{assert.equal(e.type,'reply_end');break;}}
    assert.equal(bytes,32000);
  }
  assert.equal(s.connections(),1);assert.equal(s.turns(),2);c.ws.send(JSON.stringify({type:'close'}));await once(c.ws,'close');assert.equal(s.db.released,1);
});
test('cube unauthenticated upgrade is rejected without connecting to provider',async t=>{
  const s=await setup(t),c=s.client('wrong');const [req,res]=await once(c.ws,'unexpected-response');assert.equal(res.statusCode,401);res.resume();req.destroy();assert.equal(s.connections(),0);
});

test('standby sends no microphone audio or reply and reuses the model on the next tap',async t=>{
  const s=await setup(t),c=s.client();assert.equal((await c.next()).type,'ready');
  await new Promise(r=>setTimeout(r,150));
  assert.equal(s.db.activations,0);
  assert(s.audioPackets.length>0);assert(s.audioPackets.every(packet=>packet.every(byte=>byte===0)));
  assert.equal(c.queue.length,0);
  c.ws.send(JSON.stringify({type:'listen'}));assert.equal((await c.next()).type,'listening');
  c.ws.send(Buffer.alloc(960));
  c.ws.send(JSON.stringify({type:'standby'}));assert.equal((await c.next()).type,'standby');
  await new Promise(r=>setTimeout(r,50));assert.equal(c.queue.length,0);assert.equal(s.turns(),0);
  c.ws.send(JSON.stringify({type:'listen'}));assert.equal((await c.next()).type,'listening');
  for(let i=0;i<4;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));
  assert.equal((await c.next()).type,'reply_start');let bytes=0;
  for(;;){const e=await c.next();if(Buffer.isBuffer(e)){bytes+=e.length;c.ws.send(JSON.stringify({type:'credit',bytes:e.length}));}else{assert.equal(e.type,'reply_end');break;}}
  assert.equal(bytes,32000);assert.equal(s.connections(),1);assert.equal(s.turns(),1);assert.equal(s.db.activations,1);
  c.ws.send(JSON.stringify({type:'close'}));await once(c.ws,'close');assert.equal(s.db.active,null);
});

test('standby is rejected outside a listening turn',async t=>{
  const s=await setup(t),c=s.client();await c.next();c.ws.send(JSON.stringify({type:'standby'}));
  assert.deepEqual(await c.next(),{type:'error',code:'busy'});await once(c.ws,'close');assert.equal(s.db.active,null);
});

test('idle model renewal does not consume the daily active-session allowance',async t=>{
  const s=await setup(t);
  for(let i=0;i<3;i++){const c=s.client();assert.equal((await c.next()).type,'ready');c.ws.send(JSON.stringify({type:'close'}));await once(c.ws,'close');}
  assert.equal(s.db.activations,0);assert.equal(s.db.active,null);assert.equal(s.connections(),3);
});

test('muted standby supplies only synthetic silence to keep the provider clock alive',async t=>{
  const s=await setup(t,{idleCloseMs:250}),c=s.client();assert.equal((await c.next()).type,'ready');
  await new Promise(r=>setTimeout(r,650));
  assert.equal(c.ws.readyState,WebSocket.OPEN);assert.equal(s.connections(),1);assert.equal(s.db.activations,0);
  assert(s.audioPackets.length>=5);assert(s.audioPackets.every(packet=>packet.length===4800&&packet.every(byte=>byte===0)));
  assert.equal(c.queue.length,0);c.ws.send(JSON.stringify({type:'close'}));await once(c.ws,'close');
  assert.equal(s.logs[0].inputBytes,0);assert.equal(s.db.active,null);
});

test('a vanished peer releases its lease instead of blocking the next cube connection',async t=>{
  const s=await setup(t,{peerPingMs:30,peerTimeoutMs:120}),c=s.client(token,false);assert.equal((await c.next()).type,'ready');
  assert.deepEqual(await c.next(),{type:'error',code:'peer_timeout'});await once(c.ws,'close');assert.equal(s.db.active,null);
  const next=s.client();assert.equal((await next.next()).type,'ready');
  await new Promise(r=>setTimeout(r,250));assert.equal(next.ws.readyState,WebSocket.OPEN);
  next.ws.send(JSON.stringify({type:'close'}));await once(next.ws,'close');assert.equal(s.db.active,null);
});

test('activation quota is enforced before unmuting the microphone',async t=>{
  const s=await setup(t);s.db.activate=async()=> 'limit';const c=s.client();await c.next();c.ws.send(JSON.stringify({type:'listen'}));
  assert.deepEqual(await c.next(),{type:'error',code:'limit'});await once(c.ws,'close');
  assert.equal(s.events.filter(e=>e==='session.input_audio.unmute').length,0);assert.equal(s.db.active,null);
});
test('cube output stops at its credit window until playback grants more space',async t=>{
  const s=await setup(t),c=s.client();await c.next();c.ws.send(JSON.stringify({type:'listen'}));await c.next();for(let i=0;i<4;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));await c.next();
  let bytes=0;while(bytes+960<=8192){const e=await c.next();assert(Buffer.isBuffer(e));bytes+=e.length;}
  await new Promise(r=>setTimeout(r,70));assert.equal(c.queue.length,0);assert(bytes<=8192);
  c.ws.send(JSON.stringify({type:'credit',bytes:bytes}));assert(Buffer.isBuffer(await c.next()));
});
test('continuous provider silence does not prevent the half-duplex quiet boundary',async t=>{
  const s=await setup(t,{continuousSilence:true}),c=s.client();await c.next();c.ws.send(JSON.stringify({type:'listen'}));await c.next();for(let i=0;i<4;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));assert.equal((await c.next()).type,'reply_start');
  let ended=false;for(let i=0;i<60;i++){const e=await c.next();if(Buffer.isBuffer(e))c.ws.send(JSON.stringify({type:'credit',bytes:e.length}));else{assert.equal(e.type,'reply_end');ended=true;break;}}assert(ended);
});
test('a backend pause longer than the quiet window does not cut off the final answer',async t=>{
  const s=await setup(t,{delegationDelay:90}),c=s.client();await c.next();c.ws.send(JSON.stringify({type:'listen'}));await c.next();for(let i=0;i<4;i++)c.ws.send(Buffer.alloc(960));c.ws.send(JSON.stringify({type:'commit'}));assert.equal((await c.next()).type,'reply_start');
  let bytes=0;for(;;){const event=await c.next();if(Buffer.isBuffer(event)){bytes+=event.length;c.ws.send(JSON.stringify({type:'credit',bytes:event.length}));}else{assert.equal(event.type,'reply_end');break;}}
  assert.equal(bytes,64000);
});
test('session expiry logs its cause, releases admission and permits a fresh live connection',async t=>{
  const s=await setup(t,{sessionMs:200}),first=s.client();assert.equal((await first.next()).type,'ready');const lease=s.db.active;
  const expired=await first.next();assert.deepEqual(expired,{type:'error',code:'session_expired'});await once(first.ws,'close');assert.equal(s.db.active,null);
  assert.equal(s.logs[0].reason,'session_expired');assert(!JSON.stringify(s.logs).includes(token));
  const second=s.client();assert.equal((await second.next()).type,'ready');assert.notEqual(s.db.active,lease);assert.equal(s.connections(),2);
  second.ws.send(JSON.stringify({type:'close'}));await once(second.ws,'close');assert.equal(s.db.active,null);
});
test('protocol failure logs a bounded reason and does not block the next live session',async t=>{
  const s=await setup(t),first=s.client();await first.next();first.ws.send(JSON.stringify({type:'credit',bytes:12290}));
  assert.deepEqual(await first.next(),{type:'error',code:'invalid_credit'});await once(first.ws,'close');assert.equal(s.db.active,null);assert.equal(s.logs[0].reason,'invalid_credit');
  const second=s.client();assert.equal((await second.next()).type,'ready');second.ws.send(JSON.stringify({type:'close'}));await once(second.ws,'close');assert.equal(s.db.active,null);
});

test('a tiny initial reply cannot disable the thinking timeout or prevent reconnecting',async t=>{
  const s=await setup(t,{stalledReply:true,replyMs:120}),c=s.client();await c.next();
  c.ws.send(JSON.stringify({type:'listen'}));await c.next();
  const mic=Buffer.alloc(960);for(let at=0;at<mic.length;at+=2)mic.writeInt16LE(-1000,at);
  for(let i=0;i<4;i++)c.ws.send(mic);c.ws.send(JSON.stringify({type:'commit'}));
  assert.equal((await c.next()).type,'reply_start');
  const fragment=await c.next();assert(Buffer.isBuffer(fragment));assert(fragment.length<1024);
  assert.deepEqual(await c.next(),{type:'error',code:'reply_timeout'});await once(c.ws,'close');
  assert.equal(s.db.active,null);assert.equal(s.logs[0].reason,'reply_timeout');
  assert.equal(s.logs[0].micPeak,1000);assert.equal(s.logs[0].micRms,1000);
  assert.equal(s.logs[0].turnInputBytes,3840);assert(s.logs[0].turnOutputBytes<1024);
  assert.equal(s.logs[0].pendingDelegations,2);
  const next=s.client();assert.equal((await next.next()).type,'ready');
  next.ws.send(JSON.stringify({type:'close'}));await once(next.ws,'close');
});
