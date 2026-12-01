export class Upsample24 {
  constructor(){this.tail=Buffer.alloc(0);this.position=0;}
  push(input,final=false){
    if(input.length%2)throw Error('invalid_audio');
    const data=Buffer.concat([this.tail,input]),n=data.length/2,out=Buffer.alloc(Math.ceil((n+2)*1.5)*2);let at=0;
    while(Math.floor(this.position/3)+(final?0:1)<n){
      const i=Math.floor(this.position/3),f=this.position%3,a=data.readInt16LE(i*2),b=data.readInt16LE(Math.min(i+1,n-1)*2);
      out.writeInt16LE(Math.round((a*(3-f)+b*f)/3),at);at+=2;this.position+=2;
    }
    const keep=Math.min(n,Math.floor(this.position/3));this.tail=Buffer.from(data.subarray(keep*2));this.position-=keep*3;
    return out.subarray(0,at);
  }
}

export class Pcm24Resampler {
  constructor(maxSeconds=20) {
    if(!Number.isInteger(maxSeconds)||maxSeconds<1||maxSeconds>20)throw Error('speech_duration_limit');
    this.maxBytes=48000*maxSeconds;this.received=0;this.base=0;this.output=0;
    this.pending=Buffer.alloc(0);this.closed=false;
  }
  push(chunk,final=false) {
    if(this.closed)throw Error('stream_closed');
    this.received+=chunk.length;
    if(this.received>this.maxBytes || (final && (this.received<48 || this.received%2)))throw Error('speech_duration_limit');
    this.pending=Buffer.concat([this.pending,chunk]);
    const samples=this.base+Math.floor(this.pending.length/2);
    const limit=final?Math.floor(samples*2/3):Math.max(0,Math.ceil((samples-12)/1.5));
    const out=Buffer.alloc(Math.max(0,limit-this.output)*2);let offset=0;
    while(this.output<limit) {
      const pos=this.output*1.5,center=Math.floor(pos);let sum=0,weight=0;
      for(let j=center-12;j<=center+12;++j) {
        if(j<0||j>=samples)continue;
        const x=pos-j,a=Math.PI*x*0.62;
        const w=(a===0?1:Math.sin(a)/a)*(0.5+0.5*Math.cos(Math.PI*x/13));
        sum+=this.pending.readInt16LE((j-this.base)*2)*w;weight+=w;
      }
      out.writeInt16LE(Math.max(-32768,Math.min(32767,Math.round(sum/weight))),offset);
      offset+=2;this.output++;
    }
    const keep=Math.max(this.base,Math.min(samples,Math.floor(this.output*1.5)-12));
    this.pending=Buffer.from(this.pending.subarray((keep-this.base)*2));this.base=keep;
    if(final)this.closed=true;
    return out;
  }
}
