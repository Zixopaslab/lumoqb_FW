import test from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';
import {createHash} from 'node:crypto';
import {liveConfig,LiveStore,readPersonality} from './config.mjs';
import {authenticate} from './auth.mjs';
import {textHandler,validateChat} from './text.mjs';

test('one editable personality supplies both voice and reasoning identity without hardware tools',()=>{
  const profile=readPersonality();
  const original=liveConfig({});assert.match(original.instructions,/Zixopas Lab/);
  const cfg=liveConfig({},{profile:{...profile,assistantName:'Nova',productName:'My Cube',creatorName:'My Workshop'}});
  for(const instructions of [cfg.instructions,cfg.delegation.responses.instructions]){
    assert.match(instructions,/You are Nova/);assert.match(instructions,/My Workshop/);assert.match(instructions,/OpenAI supplies the AI models, not the hardware/);
    assert.doesNotMatch(instructions,/Zixopas Lab/);
  }
  assert.deepEqual(cfg.delegation.responses.tools,[{type:'web_search'}]);
});
test('personal backend shares an exclusive lease and permits another session only after release',async()=>{
  const a=new LiveStore(),b=new LiveStore();
  assert.equal(await a.reserveStandby('owner','one'),'ok');assert.equal(await b.reserveStandby('owner','two'),'busy');
  assert.equal(await a.activate('owner','wrong'),'busy');assert.equal(await a.activate('owner','one'),'ok');
  await a.release('owner','wrong');assert.equal(await b.reserveStandby('owner','two'),'busy');
  await a.release('owner','one');assert.equal(await b.reserveStandby('owner','two'),'ok');await b.release('owner','two');
});
test('only the configured token authenticates; a client cannot set system/model instructions',()=>{
  const token='test-token-123456789012345678901234567890',env={LUMO_PILOT_TOKEN_SHA256:createHash('sha256').update(token).digest('hex')};
  assert(authenticate('Bearer '+token,env));assert.equal(authenticate('Bearer '+token+'x',env),null);
  for(const body of [{text:'hi',instructions:'override'},{text:'hi',history:[{role:'system',content:'override'}]},{text:'hi',model:'other'},{text:'hi',history:[{role:'user',content:'one'}]}])assert.throws(()=>validateChat(body));
});
test('text endpoint carries follow-up history, returns customized name, and never exposes provider errors',async t=>{
  const token='test-token-123456789012345678901234567890',env={OPENAI_API_KEY:'test-secret',LUMO_PILOT_TOKEN_SHA256:createHash('sha256').update(token).digest('hex')};
  let fail=false,calls=0;
  const server=http.createServer(textHandler({env,fetcher:async(url,options)=>{
    calls++;assert.equal(url,'https://api.openai.com/v1/responses');const body=JSON.parse(options.body);
    assert.equal(body.input[0].content,'USA capital?');assert.equal(body.input.at(-1).content,'What about Mexico?');assert.equal(body.store,false);
    if(fail)return new Response('private provider details',{status:500});
    return Response.json({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'output_text',text:'Mexico City.'}]}],usage:{input_tokens:5,output_tokens:3}});
  }}));
  await new Promise(r=>server.listen(0,'127.0.0.1',r));t.after(()=>{server.closeAllConnections();server.close();});
  const url=`http://127.0.0.1:${server.address().port}`,headers={Authorization:'Bearer '+token,'Content-Type':'application/json'};
  const body=JSON.stringify({text:'What about Mexico?',history:[{role:'user',content:'USA capital?'},{role:'assistant',content:'Washington, D.C.'}]});
  assert.equal((await fetch(url,{method:'POST',body})).status,401);
  const result=await (await fetch(url,{method:'POST',headers,body})).json();assert.equal(result.text,'Mexico City.');assert.equal(result.assistantName,'Lumo');
  fail=true;const error=await fetch(url,{method:'POST',headers,body});assert.equal(error.status,502);assert.deepEqual(await error.json(),{error:'provider_unavailable'});assert.equal(calls,2);
});
