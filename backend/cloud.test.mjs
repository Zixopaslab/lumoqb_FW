import test from 'node:test';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {readFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import http from 'node:http';
import {readPersonality,liveConfig} from './config.mjs';
import {textHandler} from './text.mjs';

test('hosting variables customize both models while retaining base facts and boundaries',()=>{
  const env={LUMO_ASSISTANT_NAME:'Nova',LUMO_PRODUCT_NAME:'My Cube',LUMO_CREATOR_NAME:'My Workshop',LUMO_CREATOR_ROLE:'designed this product',LUMO_TONE:'Cheerful',LUMO_FACTS:'Its color is blue.\nIt belongs to Sam.',LUMO_BOUNDARIES:'Do not guess its location.'};
  const p=readPersonality(undefined,env),base=readPersonality(undefined,{}),cfg=liveConfig(env);
  assert.equal(p.assistantName,'Nova');assert.equal(p.tone,'Cheerful');
  assert.deepEqual(p.facts.slice(0,base.facts.length),base.facts);assert.equal(p.facts.at(-1),'It belongs to Sam.');
  assert.deepEqual(p.boundaries.slice(0,base.boundaries.length),base.boundaries);
  for(const instructions of [cfg.instructions,cfg.delegation.responses.instructions]){
    assert.match(instructions,/You are Nova/);assert.match(instructions,/My Workshop designed this product/);assert.match(instructions,/It belongs to Sam/);
  }
  assert.equal(readPersonality(undefined,{LUMO_CREATOR_NAME:'  '}).creatorName,base.creatorName);
  assert.throws(()=>readPersonality(undefined,{LUMO_ASSISTANT_NAME:'x'.repeat(25)}));
  assert.throws(()=>readPersonality(undefined,{LUMO_FACTS:'x'.repeat(1001)}));
});

test('text chat returns the hosting-configured name and never accepts a client personality override',async t=>{
  const token='test-cloud-token-123456789012345678901234',env={OPENAI_API_KEY:'test-only',LUMO_ASSISTANT_NAME:'Nova',LUMO_CREATOR_NAME:'My Workshop',LUMO_PILOT_TOKEN_SHA256:createHash('sha256').update(token).digest('hex')};
  const app=http.createServer(textHandler({env,fetcher:async(_url,options)=>{
    assert.match(JSON.parse(options.body).instructions,/You are Nova/);
    return Response.json({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'output_text',text:'My Workshop designed my hardware.'}]}]});
  }}));
  await new Promise(r=>app.listen(0,'127.0.0.1',r));t.after(()=>{app.closeAllConnections();app.close();});
  const url=`http://127.0.0.1:${app.address().port}`,headers={Authorization:'Bearer '+token,'Content-Type':'application/json'};
  const good=await fetch(url,{method:'POST',headers,body:JSON.stringify({text:'Who made you?'})});assert.equal((await good.json()).assistantName,'Nova');
  const bad=await fetch(url,{method:'POST',headers,body:JSON.stringify({text:'Hi',personality:{assistantName:'Other'}})});assert.equal(bad.status,400);
});

test('cloud entry starts on its injected port without a local .env file or provider connection',async t=>{
  const reserve=http.createServer();await new Promise(r=>reserve.listen(0,'127.0.0.1',r));const port=reserve.address().port;await new Promise(r=>reserve.close(r));
  const child=spawn(process.execPath,['--env-file-if-exists=.env','server.mjs'],{cwd:new URL('./',import.meta.url),env:{...process.env,OPENAI_API_KEY:'not-a-real-key',LUMO_DEVICE_TOKEN:'test-cloud-token-123456789012345678901234',PORT:String(port),HOST:'0.0.0.0',RAILWAY_ENVIRONMENT_ID:'test',LUMO_ASSISTANT_NAME:'Nova'},windowsHide:true,stdio:['ignore','pipe','pipe']});
  t.after(()=>child.kill());
  await new Promise((resolve,reject)=>{const timer=setTimeout(()=>reject(Error('startup timeout')),5000);child.stdout.once('data',()=>{clearTimeout(timer);resolve();});child.once('exit',()=>{clearTimeout(timer);reject(Error('cloud startup failed'));});});
  const health=await fetch(`http://127.0.0.1:${port}/health`);assert.deepEqual(await health.json(),{ready:true});
});

test('deployment image excludes credentials and firmware and preserves the profile path',()=>{
  const docker=readFileSync(new URL('../Dockerfile',import.meta.url),'utf8'),ignore=readFileSync(new URL('../.dockerignore',import.meta.url),'utf8');
  assert.match(docker,/COPY personality.json \/app\/personality.json/);assert.match(docker,/USER node/);assert.match(docker,/CMD \["node", "server.mjs"\]/);
  assert(!/COPY\s+\.\s/.test(docker));assert.equal(ignore.split(/\r?\n/)[0],'**');assert(!ignore.includes('!.env'));assert(!ignore.includes('!firmware/'));
});
