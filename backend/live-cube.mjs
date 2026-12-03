import http from 'node:http';
import {randomUUID} from 'node:crypto';
import WebSocket,{WebSocketServer} from 'ws';
import {authenticate} from './auth.mjs';
import {LiveStore,liveConfig} from './config.mjs';
import {Upsample24,Pcm24Resampler} from './audio.mjs';
import {validateExpression} from './expressions.mjs';
const standbySilence=Buffer.alloc(4800).toString('base64'); // 100 ms, 24 kHz mono PCM16; never microphone input.

// Half-duplex adapter for the original cube. Credits bound device-side audio
// memory; one provider session retains dialogue across all spoken turns.
export function createLiveCubeServer({env=process.env,storeFactory=()=>new LiveStore(env),defer=()=>{},quietMs=1500,sessionMs=180000,replyMs=25000,peerPingMs=10000,peerTimeoutMs=25000,expressionAckMs=2500,
  log=summary=>console.info('Lumo Live cube lifecycle',JSON.stringify(summary)),
  connect=()=>new WebSocket('wss://api.openai.com/v1/live/sessions',{headers:{Authorization:`Bearer ${env.OPENAI_API_KEY}`},maxPayload:262144,perMessageDeflate:false,handshakeTimeout:15000})}={}){
  const server=http.createServer((req,res)=>{res.writeHead(426);res.end('WebSocket required');});
  const sockets=new WebSocketServer({noServer:true,maxPayload:1024,perMessageDeflate:false});
  server.on('upgrade',(req,socket,head)=>{
    if(req.url!=='/api/lumo-live-cube'){socket.end('HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n');return;}
    const owner=authenticate(req.headers.authorization,env);
    if(!owner||env.LUMO_LIVE_ENABLED!=='1'||!env.OPENAI_API_KEY){socket.end('HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\n');return;}
    sockets.handleUpgrade(req,socket,head,peer=>{
      let resolve;const lifetime=new Promise(r=>resolve=r);defer(lifetime);
      sockets.emit('connection',peer,owner+'-cube',resolve,req.headers['x-lumo-expressions']==='1');
    });
  });
  sockets.on('connection',(peer,owner,resolve,expressions)=>{
      let upstream,store,lease,id,closed=false,activated=false,state='admission',credit=0,queued=0,generated=0,started=false,ended=false;
    let input,output,turnBytes=0,queue=[],quietTimer,admission,setupTimer,turnIndex=0,lastVoiceAt=0,lastBackendAt=0;
    const pendingDelegations=new Set();
    const expressionRequests=new Map(),toolJobs=new Set(),toolCalls=new Set();
    let toolCount=0,toolBatch=0,completedBatch=0,toolsComplete=false;
    const connectedAt=Date.now();let peerAt=connectedAt,failureReason=null,sessionInputBytes=0,sessionOutputBytes=0,micPeak=0,micEnergy=0,micSamples=0;
    const send=msg=>{if(peer.readyState!==WebSocket.OPEN||peer.bufferedAmount>32768)throw Error('peer_backpressure');peer.send(JSON.stringify(msg));};
    const provider=msg=>{if(upstream?.readyState!==WebSocket.OPEN||upstream.bufferedAmount>65536)throw Error('provider_backpressure');upstream.send(JSON.stringify(msg));};
    const timers=new Set();
    const later=(fn,ms)=>{const timer=setTimeout(()=>{timers.delete(timer);fn();},ms);timers.add(timer);return timer;};
    const release=async()=>{await admission?.catch(()=>{});if(store&&lease)await store.release(owner,lease,id).catch(()=>{});};
    const cleanup=()=>{
      if(closed)return;closed=true;for(const timer of timers)clearTimeout(timer);
      for(const complete of expressionRequests.values())complete({error:'device_disconnected'});expressionRequests.clear();
      log({reason:failureReason||'peer_closed',state,ageMs:Date.now()-connectedAt,turns:turnIndex,inputBytes:sessionInputBytes,outputBytes:sessionOutputBytes,turnInputBytes:turnBytes,turnOutputBytes:generated,pendingDelegations:pendingDelegations.size,micPeak,micRms:micSamples?Math.round(Math.sqrt(micEnergy/micSamples)):0});
      let drained=Promise.resolve();
      if(upstream?.readyState===WebSocket.OPEN){drained=new Promise(done=>{const timer=setTimeout(()=>{upstream.terminate();done();},2000);upstream.once('close',()=>{clearTimeout(timer);done();});});try{provider({type:'session.close'});}catch{upstream.terminate();}}else upstream?.terminate();
      void Promise.allSettled([release(),drained]).finally(resolve);
    };
    const fail=code=>{if(closed)return;failureReason=code;try{send({type:'error',code});}catch{}peer.close(1011,'live cube unavailable');cleanup();};
    const continueTools=()=>{
      if(closed||!toolsComplete||toolJobs.size||completedBatch===toolBatch)return;
      completedBatch=toolBatch;provider({type:'response.create'});
    };
    const handleTool=item=>{
      if(typeof item.call_id!=='string'||item.call_id.length>128||toolCalls.has(item.call_id))return;
      if(toolCalls.size>=64){fail('tool_limit');return;}
      toolCalls.add(item.call_id);++toolBatch;
      const job=(async()=>{
        let result;
        try{
          if(!expressions||item.name!=='set_face_expression')result={error:'unsupported_tool'};
          else if(++toolCount>4)result={error:'tool_limit'};
          else{
            const action=validateExpression(JSON.parse(item.arguments));
            result=await new Promise(resolve=>{
              if(closed||expressionRequests.size){resolve({error:'device_busy'});return;}
              const id=randomUUID().replaceAll('-','');
              const timer=later(()=>{expressionRequests.delete(id);resolve({error:'device_timeout'});},expressionAckMs);
              expressionRequests.set(id,value=>{clearTimeout(timer);resolve(value);});
              try{send({type:'expression',id,...action});}catch{expressionRequests.delete(id);clearTimeout(timer);resolve({error:'device_disconnected'});}
            });
          }
        }catch{result={error:'invalid_expression'};}
        if(!closed)provider({type:'response.item.create',item:{type:'function_call_output',call_id:item.call_id,output:JSON.stringify(result)}});
      })();
      toolJobs.add(job);void job.catch(()=>fail('tool_failed')).finally(()=>{toolJobs.delete(job);try{continueTools();}catch{fail('tool_failed');}});
    };
    const flush=()=>{
      if(state!=='reply'||closed)return;
      if(queue.length&&!started){send({type:'reply_start'});started=true;}
      while(queue.length&&credit>=queue[0].length){const pcm=queue.shift();credit-=pcm.length;queued-=pcm.length;peer.send(pcm,{binary:true});}
      if(ended&&!queue.length){send({type:'reply_end'});state='played';}
    };
    const publish=pcm=>{
      generated+=pcm.length;sessionOutputBytes+=pcm.length;if(generated>640000)throw Error('reply_too_long');
      for(let at=0;at<pcm.length;at+=960){const block=Buffer.from(pcm.subarray(at,at+960));queue.push(block);queued+=block.length;}
      if(queued>640000)throw Error('audio_backpressure');flush();
    };
    peer.on('close',cleanup);peer.on('error',cleanup);
    peer.on('pong',()=>{peerAt=Date.now();});
    later(function heartbeat(){
      if(closed)return;
      if(Date.now()-peerAt>=peerTimeoutMs){fail('peer_timeout');return;}
      if(peer.readyState===WebSocket.OPEN)peer.ping();
      later(heartbeat,peerPingMs);
    },peerPingMs);
    later(()=>fail('session_expired'),sessionMs);
    setupTimer=later(()=>fail('connect_timeout'),25000);
    void (async()=>{
      try{
        store=storeFactory();lease=randomUUID();admission=store.reserveStandby(owner,lease);
        const admitted=await admission;if(admitted!=='ok'){lease=null;fail(admitted);return;}if(closed){await release();return;}
        upstream=connect();state='connecting';
        upstream.on('open',()=>{
          try{
          const session=liveConfig(env,{expressions});delete session.client;
          session.audio={format:{type:'audio/pcm',rate:24000},output:session.audio.output};
          session.instructions+=' This device takes turns listening and speaking. Do not make listening sounds, acknowledgments, or backchannels. Wait for a complete question, then give one concise complete answer without a long pause inside it.';
          provider({type:'session.start',session});
          }catch{fail('provider_start_failed');}
        });
        upstream.on('message',raw=>{
          let event;
          try{
            event=JSON.parse(raw);
            if(event.type==='session.delegation.created'&&event.delegation?.target==='responses'){
              for(const key of [event.delegation.id,event.delegation.response_id])if(typeof key==='string')pendingDelegations.add(key);
            }
            if(event.type==='response.event'){
              const nested=event.event;
              if(nested?.type==='response.created')toolsComplete=false;
              if(nested?.type==='response.output_item.done'&&nested.item?.type==='function_call')handleTool(nested.item);
              const keys=[event.delegation_id,nested?.response?.id].filter(key=>typeof key==='string');
              if(['response.created','response.in_progress'].includes(nested?.type))for(const key of keys)pendingDelegations.add(key);
              if(['response.completed','response.failed','response.incomplete'].includes(nested?.type)){
                for(const key of keys)pendingDelegations.delete(key);lastBackendAt=Date.now();
                const code=nested.response?.error?.code;
                log({event:'backend_response',status:nested.type,code:typeof code==='string'&&/^[a-z_]{1,64}$/.test(code)?code:null});
                toolsComplete=nested.type==='response.completed';continueTools();
              }
            }
            if(event.type==='error'){fail('provider_error');return;}
            if(event.type==='session.started'){
              id=event.session?.id;if(typeof id!=='string')throw Error('missing_session');
              provider({type:'session.input_audio.mute',event_id:'initial-mute'});return;
            }
            if(event.type==='session.input_audio.muted'&&state==='connecting'){clearTimeout(setupTimer);state='ready';send({type:'ready',model:env.LUMO_LIVE_MODEL||'gpt-live-1.1'});return;}
            if(event.type==='session.input_audio.muted'&&state==='parking'){state='ready';send({type:'standby'});return;}
            if(event.type==='session.input_audio.unmuted'&&state==='unmuting'){state='capture';send({type:'listening'});return;}
            if(event.type==='session.output_audio.delta'){
              if(['connecting','ready','admitting','unmuting','parking'].includes(state))return; // Ignore unsolicited speech while RX is not admitted.
              const pcm=Buffer.from(event.delta,'base64');if(!pcm.length||pcm.length%2)throw Error('invalid_audio');
              let peak=0;for(let at=0;at<pcm.length;at+=2)peak=Math.max(peak,Math.abs(pcm.readInt16LE(at)));
              const voiced=peak>180;
              // Live emits a continuous audio clock, including silent packets.
              // Those packets must not keep a half-duplex reply open forever.
              if(!voiced&&(!lastVoiceAt||ended||Date.now()-lastVoiceAt>250))return;
              if(!['capture','reply'].includes(state)||ended)throw Error('unexpected_audio');
              publish(output.push(pcm));if(!voiced)return;
              lastVoiceAt=Date.now();clearTimeout(quietTimer);
              // GPT-Live has no output-audio-done event. This adapter uses an
              // explicit quiet window, never a fabricated provider EOF.
              quietTimer=later(function finishOutput(){try{if(state==='capture'||pendingDelegations.size||toolJobs.size||Date.now()-Math.max(lastVoiceAt,lastBackendAt)<quietMs){quietTimer=later(finishOutput,quietMs);return;}if(state!=='reply')return;publish(output.push(Buffer.alloc(0),true));ended=true;flush();}catch{fail('audio_end_failed');}},quietMs);
            }
            if(event.type==='session.closed'){peer.close(1000,'session closed');cleanup();}
          }catch(error){console.info('Lumo Live cube event failure',JSON.stringify({type:typeof event?.type==='string'?event.type.slice(0,80):'unknown',state,reason:['missing_session','unexpected_audio','invalid_audio','reply_too_long','speech_duration_limit','audio_backpressure','peer_backpressure'].includes(error.message)?error.message:'invalid_event'}));fail('invalid_provider_event');}
        });
        upstream.on('error',()=>fail('provider_connection_failed'));upstream.on('close',()=>{if(!closed)fail('provider_closed');});
        // Muting inference does not stop the WebSocket audio clock. Supply
        // synthetic silence whenever hardware capture is not feeding it.
        later(function clock(){
          if(closed)return;
          if(['ready','reply','played'].includes(state)){
            try{provider({type:'session.input_audio.append',audio:standbySilence});}
            catch{fail('provider_backpressure');return;}
          }
          later(clock,100);
        },100);
      }catch{fail('setup_failed');}
    })();
    peer.on('message',(raw,binary)=>{
      try{
        if(closed)return;
        peerAt=Date.now();
        if(binary){
          if(state!=='capture'||!raw.length||raw.length>960||raw.length%2||(turnBytes+=raw.length)>768000)throw Error('invalid_audio');
          sessionInputBytes+=raw.length;
          for(let at=0;at<raw.length;at+=2){const sample=raw.readInt16LE(at);micPeak=Math.max(micPeak,Math.abs(sample));micEnergy+=sample*sample;++micSamples;}
          const pcm=input.push(raw);if(pcm.length)provider({type:'session.input_audio.append',audio:pcm.toString('base64')});return;
        }
        const msg=JSON.parse(raw);
        if(msg.type==='expression_result'){
          const complete=expressionRequests.get(msg.id);
          if(!expressions||!complete||typeof msg.ok!=='boolean')throw Error('invalid_message');
          expressionRequests.delete(msg.id);complete(msg.ok?{status:'applied',note:'The requested temporary face animation has started on all six displays.'}:{error:'device_rejected'});
        }else if(msg.type==='listen'){
          if(!['ready','played'].includes(state))throw Error('busy');
          state='admitting';
          void (async()=>{
            if(!activated){admission=store.activate(owner,lease);const result=await admission;if(result!=='ok'){fail(result);return;}activated=true;}
            if(closed)return;
            ++turnIndex;toolCount=0;state='unmuting';credit=0;queue=[];queued=generated=turnBytes=lastVoiceAt=micPeak=micEnergy=micSamples=0;started=ended=false;input=new Upsample24();output=new Pcm24Resampler(20);
            provider({type:'session.input_audio.unmute'});
          })().catch(()=>fail('setup_failed'));
        }else if(msg.type==='standby'){
          if(state!=='capture')throw Error('busy');
          // No commit/tail: an idle listening window must not request a reply.
          clearTimeout(quietTimer);queue=[];queued=credit=0;state='parking';
          provider({type:'session.input_audio.mute',event_id:'standby-mute'});
        }else if(msg.type==='commit'){
          if(state!=='capture'||turnBytes<3200)throw Error('invalid_commit');
          const tail=input.push(Buffer.alloc(0),true);if(tail.length)provider({type:'session.input_audio.append',audio:tail.toString('base64')});
          provider({type:'session.input_audio.append',audio:Buffer.alloc(14400).toString('base64')});
          provider({type:'session.input_audio.mute'});state='reply';credit=8192;flush();
          // A tiny resampler tail/noise packet can send reply_start without
          // supplying even 32 ms of PCM. It must not disable this watchdog.
          const committedTurn=turnIndex;later(()=>{if(turnIndex===committedTurn&&state==='reply'&&generated<1024)fail('reply_timeout');},replyMs);
        }else if(msg.type==='credit'){
          if(!Number.isInteger(msg.bytes)||msg.bytes<2||msg.bytes%2||credit+msg.bytes>12288)throw Error('invalid_credit');if(state==='played')return;if(state!=='reply')throw Error('invalid_credit');credit+=msg.bytes;flush();
        }else if(msg.type==='close'){peer.close(1000,'user ended');cleanup();}
        else if(msg.type==='ping')send({type:'pong'});
        else throw Error('invalid_message');
      }catch(error){fail(['invalid_audio','busy','invalid_commit','invalid_credit','invalid_message','provider_backpressure','peer_backpressure'].includes(error.message)?error.message:'invalid_client_message');}
    });
  });
  server.on('close',()=>{for(const peer of sockets.clients)peer.terminate();sockets.close();});return server;
}
