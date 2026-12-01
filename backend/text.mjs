import {authenticate} from './auth.mjs';
import {liveConfig,readPersonality} from './config.mjs';

export function validateChat(body){
  if(!body||Object.keys(body).some(k=>!['text','history'].includes(k))||typeof body.text!=='string'||!body.text.trim()||body.text.length>4000)throw Error('invalid_request');
  const history=body.history??[];
  if(!Array.isArray(history)||history.length>20||history.length%2||JSON.stringify(history).length>48000)throw Error('invalid_history');
  for(const [i,v] of history.entries())if(!v||Object.keys(v).some(k=>!['role','content'].includes(k))||v.role!==(i%2?'assistant':'user')||typeof v.content!=='string'||!v.content.trim()||v.content.length>8000)throw Error('invalid_history');
  return [...history,{role:'user',content:body.text.trim()}];
}
export function textHandler({env,fetcher=fetch}){
  return async(req,res)=>{
    const reply=(code,body)=>{res.writeHead(code,{'Content-Type':'application/json','Cache-Control':'no-store'});res.end(JSON.stringify(body));};
    if(req.method!=='POST')return reply(405,{error:'method_not_allowed'});
    if(!authenticate(req.headers.authorization,env))return reply(401,{error:'unauthorized'});
    if(!req.headers['content-type']?.startsWith('application/json'))return reply(415,{error:'json_required'});
    let input;
    try{const parts=[];let size=0;for await(const p of req){if((size+=p.length)>65536)return reply(413,{error:'too_large'});parts.push(p);}input=validateChat(JSON.parse(Buffer.concat(parts)));}
    catch{return reply(400,{error:'invalid_request'});}
    const controller=new AbortController(),timer=setTimeout(()=>controller.abort(),90000),started=performance.now();
    const abort=()=>controller.abort();res.once('close',abort);
    try{
      const profile=readPersonality(undefined,env),cfg=liveConfig(env,{profile}).delegation.responses;
      const result=await fetcher('https://api.openai.com/v1/responses',{method:'POST',redirect:'error',signal:controller.signal,
        headers:{Authorization:`Bearer ${env.OPENAI_API_KEY}`,'Content-Type':'application/json'},body:JSON.stringify({...cfg,input,store:false,max_output_tokens:2048})});
      if(!result.ok){await result.body?.cancel();return reply(result.status===429?429:502,{error:'provider_unavailable'});}
      const body=await result.json();if(body.status!=='completed'||!Array.isArray(body.output))throw Error('invalid_response');
      const content=body.output.filter(v=>v.type==='message'&&v.role==='assistant').flatMap(v=>v.content??[]);
      const text=content.filter(v=>v.type==='output_text').map(v=>v.text).join('\n');
      if(!text.trim()||text.length>8000)throw Error('invalid_response');
      const sources=content.flatMap(v=>v.annotations??[]).filter(v=>v.type==='url_citation'&&/^https?:\/\//.test(v.url)).map(v=>({title:v.title,url:v.url}));
      return reply(200,{text,sources,assistantName:profile.assistantName,model:cfg.model,elapsedMs:Math.round(performance.now()-started),usage:body.usage});
    }catch{if(!res.destroyed)return reply(502,{error:'chat_unavailable'});}
    finally{clearTimeout(timer);res.off('close',abort);}
  };
}
