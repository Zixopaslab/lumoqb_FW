import {createHash,timingSafeEqual} from 'node:crypto';
export function authenticate(header,env){
  const token=/^Bearer ([A-Za-z0-9_-]{32,128})$/.exec(header||'')?.[1];
  const expected=env.LUMO_PILOT_TOKEN_SHA256||'';
  if(!token||!/^[a-f0-9]{64}$/.test(expected))return null;
  return timingSafeEqual(createHash('sha256').update(token).digest(),Buffer.from(expected,'hex'))?expected.slice(0,32):null;
}
