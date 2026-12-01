import {createHash} from 'node:crypto';
import {createLiveCubeServer} from './live-cube.mjs';
import {readPersonality} from './config.mjs';
import {textHandler} from './text.mjs';

const env={...process.env};
if(!env.OPENAI_API_KEY)throw Error('Set OPENAI_API_KEY in hosting variables or backend/.env');
if(!/^[A-Za-z0-9_-]{32,128}$/.test(env.LUMO_DEVICE_TOKEN||''))throw Error('Set a random LUMO_DEVICE_TOKEN of 32-128 letters, digits, underscore or hyphen');
env.LUMO_PILOT_TOKEN_SHA256=createHash('sha256').update(env.LUMO_DEVICE_TOKEN).digest('hex');env.LUMO_LIVE_ENABLED='1';
readPersonality(undefined,env);
const server=createLiveCubeServer({env});server.removeAllListeners('request');
const chat=textHandler({env});
server.on('request',(req,res)=>{
  if(req.url==='/api/lumo-text')return void chat(req,res);
  if(req.url==='/health'&&req.method==='GET'){res.writeHead(200,{'Content-Type':'application/json'});res.end('{"ready":true}');return;}
  res.writeHead(404);res.end();
});
server.listen(Number(env.PORT)||8787,env.HOST||(env.RAILWAY_ENVIRONMENT_ID?'0.0.0.0':'127.0.0.1'),()=>console.log('AI-only backend listening. HTTPS is handled by the hosting edge or reverse proxy.'));
for(const name of ['SIGINT','SIGTERM'])process.once(name,()=>{server.close();setTimeout(()=>process.exit(),2500).unref();});
