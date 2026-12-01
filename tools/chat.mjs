import {readFile} from 'node:fs/promises';
import {pathToFileURL} from 'node:url';
import {createInterface} from 'node:readline/promises';
import {stdin,stdout} from 'node:process';
import {setTimeout as pause} from 'node:timers/promises';

export async function typeReply(text,output=stdout){
  // Animate interactive terminals; keep redirected output fast and readable.
  if(!output.isTTY){output.write(text);return;}
  const characters=[...new Intl.Segmenter(undefined,{granularity:'grapheme'}).segment(text)].map(v=>v.segment);
  const delay=35;
  for(const [index,character] of characters.entries()){
    output.write(character);
    if(index<characters.length-1){
      const next=characters[index+1],previous=characters[index-1]??'';
      const numericSeparator=/[.,]/.test(character)&&/\d/.test(previous)&&/\d/.test(next);
      const punctuationContinues=/^[.,!?;:،؛؟…]$/.test(next);
      const extra=numericSeparator||punctuationContinues?0:/^[.!?؟…]$/.test(character)?450:/^[,;:،؛]$/.test(character)?200:0;
      await pause(delay+extra);
    }
  }
}

export async function localConfiguration(env=process.env){
  const file=await readFile(new URL('../include/local_config.h',import.meta.url),'utf8').catch(()=>'');
  const token=env.LUMO_DEVICE_TOKEN||file.match(/^#define LUMO_AI_DEVICE_TOKEN "([^"]+)"/m)?.[1];
  const base=env.LUMO_API_BASE_URL||file.match(/^#define LUMO_AI_BASE_URL "([^"]+)"/m)?.[1]||'http://127.0.0.1:8787';
  if(!token)throw Error('Set LUMO_DEVICE_TOKEN or copy and edit include/local_config.h.');
  const url=new URL('/api/lumo-text',base);
  const loopback=['127.0.0.1','localhost','[::1]'].includes(url.hostname);
  if(url.username||url.password||url.protocol!=='https:'&&!(url.protocol==='http:'&&loopback))throw Error('Use HTTPS, or HTTP on loopback for a local terminal test.');
  return {url,token};
}
export async function ask(text,history,cfg,fetcher=fetch){
  const r=await fetcher(cfg.url,{method:'POST',redirect:'error',headers:{Authorization:`Bearer ${cfg.token}`,'Content-Type':'application/json'},body:JSON.stringify({text,history}),signal:AbortSignal.timeout(100000)});
  const result=await r.json().catch(()=>({}));
  if(!r.ok)throw Error(`HTTP ${r.status}: ${result.error||'chat_unavailable'}`);
  if(typeof result.text!=='string')throw Error('Invalid chat response.');
  return result;
}
export async function main(args=process.argv.slice(2)){
  if(args.includes('--help')){console.log('node tools/chat.mjs [--ask "Your question"]\nInteractive commands: /reset, /exit. History stays in terminal memory (last 10 turns).');return;}
  if(args.length&&!(args.length===2&&args[0]==='--ask'))throw Error('Use --help, --ask "Your question", or no arguments for interactive chat.');
  const cfg=await localConfiguration(),history=[];
  const run=async text=>{
    if(!text.trim()||text.length>4000)throw Error('Enter a question of 1–4000 characters.');
    const result=await ask(text,history,cfg);
    stdout.write('\n'+(result.assistantName||'Assistant')+': ');
    await typeReply(result.text);
    stdout.write('\n');
    for(const source of result.sources??[])console.log(`Source: ${source.title} — ${source.url}`);
    console.log(`[${result.model}; ${(result.elapsedMs/1000).toFixed(2)} s; ${result.usage?.input_tokens??0} input / ${result.usage?.output_tokens??0} output tokens]\n`);
    history.push({role:'user',content:text},{role:'assistant',content:result.text});
    while(history.length>20||JSON.stringify(history).length>48000)history.splice(0,2);
  };
  if(args[0]==='--ask')return run(args[1]);
  console.log('AI Assistance terminal chat — text API usage applies. No voice session is opened.\n/reset clears history; /exit quits. No device controls.\n');
  const rl=createInterface({input:stdin,output:stdout});
  try{while(true){
    const text=(await rl.question('You: ')).trim();
    if(text==='/exit')break;
    if(text==='/reset'){history.length=0;console.log('Conversation cleared.');continue;}
    if(!text)continue;
    try{await run(text);}catch(error){console.error(error.message);}
  }}catch(error){if(error.code!=='ABORT_ERR'&&error.code!=='ERR_USE_AFTER_CLOSE')throw error;}finally{rl.close();}
}
if(process.argv[1]&&pathToFileURL(process.argv[1]).href===import.meta.url)main().catch(error=>{console.error(error.message);process.exitCode=1;});
