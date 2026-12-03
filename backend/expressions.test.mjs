import test from 'node:test';
import assert from 'node:assert/strict';
import {validateExpression} from './expressions.mjs';
import {liveConfig} from './config.mjs';
test('expression requests admit only the supported names and bounded integer durations',()=>{
  for(const expression of ['neutral','laugh','wonder','cry','dizzy'])assert.deepEqual(validateExpression({expression,duration_ms:8000}),{name:expression,durationMs:8000});
  for(const args of [null,[],{expression:'laugh',duration_ms:999},{expression:'cry',duration_ms:12001},{expression:'wonder',duration_ms:1000.5},{expression:'dizzy',duration_ms:'8000'},{expression:'restart',duration_ms:8000},{expression:'cry',duration_ms:8000,url:'https://example.org'}])assert.throws(()=>validateExpression(args));
});
test('only capability-aware voice sessions can request acting; prompts distinguish medical questions',()=>{
  const off=liveConfig({}),on=liveConfig({},{expressions:true});assert.equal(off.delegation.responses.tools.length,1);
  assert.equal(on.delegation.responses.tools[1].name,'set_face_expression');assert.match(on.instructions,/always delegate to set_face_expression/);assert.match(on.instructions,/factual discussions of crying or vertigo/);assert.match(on.instructions,/Respect negations/);
  assert.match(on.instructions,/can only animate its own face/);assert.doesNotMatch(on.instructions,/cannot control other cube apps, timers, alarms or displays through AI commands/);
});
